"""Loopback-only JSON receiver and game snapshot bridge. Standard library only."""
import argparse
import json
import socket
import threading
import time
import urllib.request
import urllib.error
import uuid
import webbrowser
import math
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MAX_BODY = 32 * 1024 * 1024
GAME_SNAPSHOT_VERSION = 2
DEFAULT_PORT = 8765
DEFAULT_PORTS = range(DEFAULT_PORT, DEFAULT_PORT + 5)
WORLD_FIELDS = ('features', 'worldMap')
WORLD_START = b',"features":['
WORLD_HEADER = 'X-World-Revision'


class MonitorServer(ThreadingHTTPServer):
    def server_bind(self):
        if hasattr(socket, 'SO_EXCLUSIVEADDRUSE'):
            # Windows SO_REUSEADDR can otherwise bind over a running listener.
            self.allow_reuse_address = False
            self.socket.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
        super().server_bind()


def validate(data):
    if not isinstance(data, dict) or data.get('type') != 'snapshot':
        raise ValueError('type=snapshot required')
    game = data.get('source') == 'game'
    if data.get('schemaVersion') != (GAME_SNAPSHOT_VERSION if game else 1):
        raise ValueError('unsupported snapshot version; restart the game after rebuilding')
    catalog = {}
    if game:
        categories = ('생활',)*14 + ('공공·안전',)*6 + ('산업',)*11 + ('연구',)*4 + ('기반·통신',)*5
        entries = data.get('buildingCatalog')
        if not isinstance(entries, list) or len(entries) not in (35, 38, 39, 40):
            raise ValueError('buildingCatalog: current or legacy types required')
        retired = {35: {1, 3, 16, 30, 39}, 38: {1, 3}, 39: {1}, 40: set()}[len(entries)]
        type_ids = [i for i in range(40) if i not in retired]
        for type_id, entry in zip(type_ids, entries):
            if (not isinstance(entry, dict) or type(entry.get('typeId')) is not int
                    or entry['typeId'] != type_id or entry.get('category') != categories[type_id]
                    or any(not isinstance(entry.get(k), str) or not entry[k] for k in ('name', 'modelSlug'))):
                raise ValueError('buildingCatalog: ordered typeId, name, category and modelSlug required')
            catalog[type_id] = entry
        if any(len({entry[key] for entry in entries}) != len(entries) for key in ('name', 'modelSlug')):
            raise ValueError('buildingCatalog: names and model slugs must be unique')
    groups = ['cities', 'npcs', 'events']
    if 'enemies' in data:
        groups.append('enemies')
    for key in groups:
        items = data.get(key)
        if not isinstance(items, list) or len(items) > 10000:
            raise ValueError(f'{key}: array required (max 10000)')
        ids = set()
        for item in items:
            if not isinstance(item, dict) or not isinstance(item.get('id'), str) or item['id'] in ids:
                raise ValueError(f'{key}: unique string id required')
            ids.add(item['id'])
    city_ids = {c['id'] for c in data['cities']}
    def check_bounds(item):
        bounds = item.get('bounds')
        if bounds is None:
            return
        if (not isinstance(bounds, dict) or
                any(type(bounds.get(k)) not in (int, float) or not math.isfinite(bounds[k])
                    for k in ('minX', 'minY', 'maxX', 'maxY')) or
                bounds['minX'] >= bounds['maxX'] or bounds['minY'] >= bounds['maxY']):
            raise ValueError('bounds: finite nonempty rectangle required')
    for city in data['cities']:
        check_bounds(city)
    districts = data.get('districts', [])
    if not isinstance(districts, list) or len(districts) > 10000:
        raise ValueError('districts: array required (max 10000)')
    district_cities = {}
    for district in districts:
        if (not isinstance(district, dict) or not isinstance(district.get('id'), str)
                or district['id'] in district_cities or district.get('cityId') not in city_ids):
            raise ValueError('districts: unique string id and valid cityId required')
        district_cities[district['id']] = district['cityId']
        check_bounds(district)
    player = data.get('player')
    if player is not None:
        if not isinstance(player, dict):
            raise ValueError('player: object required')
        district_id, city_id = player.get('districtId'), player.get('cityId')
        if city_id is not None and city_id not in city_ids:
            raise ValueError('player: unknown cityId')
        if district_id is not None and (district_id not in district_cities or district_cities[district_id] != city_id):
            raise ValueError('player: invalid districtId or cityId')
    for item in data['npcs'] + data['events'] + data.get('enemies', []):
        if item.get('cityId') not in city_ids:
            raise ValueError('unknown cityId')
        district_id = item.get('districtId')
        if district_id is not None and (district_id not in district_cities or district_cities[district_id] != item['cityId']):
            raise ValueError('invalid districtId or cityId')
    for npc in data['npcs']:
        if not isinstance(npc.get('knownNews', []), list) or not all(isinstance(n, str) for n in npc.get('knownNews', [])):
            raise ValueError('knownNews: string array required')
    for item in data['cities'] + data['npcs']:
        if item.get('hostileTo') is not None and (not isinstance(item['hostileTo'], list) or not all(isinstance(n, str) for n in item['hostileTo'])):
            raise ValueError('hostileTo: string array or null required')
    counts = data.get('counts')
    if not isinstance(counts, dict) or any(type(counts.get(k)) is not int or counts[k] < 0 for k in ('npcs', 'monsters')):
        raise ValueError('counts: nonnegative integer npcs and monsters required')
    if counts['npcs'] != len(data['npcs']):
        raise ValueError('counts.npcs must match npcs array')
    if 'enemies' in data:
        if counts['monsters'] != len(data['enemies']):
            raise ValueError('counts.monsters must match enemies array')
        for enemy in data['enemies']:
            point = enemy.get('position')
            if (enemy.get('districtId') not in district_cities or not isinstance(point, dict)
                    or any(type(point.get(axis)) not in (int, float) or not math.isfinite(point[axis]) for axis in ('x', 'y'))
                    or any(not isinstance(enemy.get(key), str) for key in ('role', 'state'))):
                raise ValueError('enemies: district, finite position, role and state required')
    features = data.get('features', [])
    if not isinstance(features, list) or len(features) > 50000:
        raise ValueError('features: array required (max 50000)')
    feature_ids = set()
    for f in features:
        if (not isinstance(f, dict) or not isinstance(f.get('id'), str) or f['id'] in feature_ids
                or f.get('cityId') not in city_ids or district_cities.get(f.get('districtId')) != f.get('cityId')
                or f.get('kind') not in ('building', 'facility')):
            raise ValueError('features: valid unique id, cityId, districtId and kind required')
        feature_ids.add(f['id'])
        if any(not isinstance(f.get(k), str) for k in ('name', 'type', 'category', 'address')):
            raise ValueError('features: name, type, category and address strings required')
        if game:
            key = f.get('typeId')
            entry = catalog.get(key) if type(key) is int else None
            model = f.get('modularModel')
            if (entry is None or f['type'] != entry['name'] or f['category'] != entry['category']
                    or not isinstance(model, dict) or model.get('slug') != entry['modelSlug']):
                raise ValueError('features: type and 3D model must match the building catalog')
        p = f.get('position')
        if not isinstance(p, dict) or any(type(p.get(k)) not in (int, float) or not math.isfinite(p[k]) for k in ('x', 'y')):
            raise ValueError('features: finite position required')
    world_map = data.get('worldMap')
    if world_map is not None:
        if not isinstance(world_map, dict):
            raise ValueError('worldMap: object required')
        rows = world_map.get('rows')
        if (not isinstance(rows, list) or not 1 <= len(rows) <= 1025 or not isinstance(rows[0], str)
                or not 1 <= len(rows[0]) <= 1025
                or any(not isinstance(row, str) or len(row) != len(rows[0]) or set(row) - set('rbuqcwfam') for row in rows)):
            raise ValueError('worldMap: valid rectangular terrain rows required')
        for k in ('minX', 'minY', 'maxX', 'maxY', 'step'):
            if type(world_map.get(k)) not in (int, float) or not math.isfinite(world_map[k]):
                raise ValueError('worldMap: finite bounds and step required')
        if world_map['maxX'] <= world_map['minX'] or world_map['maxY'] <= world_map['minY'] or world_map['step'] <= 0:
            raise ValueError('worldMap: invalid bounds or step')
    return data


def world_links(data):
    return ({c['id'] for c in data['cities']},
            {d['id']: d['cityId'] for d in data.get('districts', [])},
            data.get('buildingCatalog'))


def is_game_live_snapshot(data):
    return (isinstance(data, dict) and data.get('source') == 'game'
            and not any(field in data for field in WORLD_FIELDS))


class State:
    def __init__(self, snapshot):
        self.snapshot = snapshot
        self.lock = threading.Lock()
        self.snapshot_json = b'null'
        self.received = 0
        self.signature = None
        self.error = None
        self.world_tail = None
        self.world_links = None
        self.world_revision = None
        self.live_json = None
        self.static_world = None
        self.feature_changes = None
        self._invalidate_responses()

    def _invalidate_responses(self):
        self.response = self.live_response = None
        self.etag = f'"{uuid.uuid4().hex}"'

    def _encode_response(self, snapshot_json):
        metadata = json.dumps({'receivedAt': self.received, 'error': self.error}, ensure_ascii=False).encode('utf-8')
        return b''.join((b'{"snapshot":', snapshot_json, b',', metadata[1:]))

    def _set_snapshot(self, snapshot_json, live_json=None, world_tail=None, links=None):
        self.feature_changes = None
        if world_tail is not self.world_tail:
            self.world_revision = uuid.uuid4().hex if world_tail is not None else None
        self.live_json = live_json
        self.world_tail = world_tail
        self.world_links = links
        self.snapshot_json = snapshot_json
        self.received = int(time.time() * 1000)
        self.error = None
        self._invalidate_responses()

    def post(self, snapshot_json):
        with self.lock:
            self._set_snapshot(snapshot_json)

    def _read_snapshot(self, snapshot_json):
        if b'"storageVersion"' in snapshot_json:
            live = json.loads(snapshot_json)
            if 'storageVersion' in live:
                self._read_split(live)
                return
        # The game writes the large features and terrain arrays last. Reuse a
        # previously validated suffix only when every byte and its references match.
        if self.world_tail is not None and snapshot_json.endswith(self.world_tail):
            live_json = snapshot_json[:-len(self.world_tail)] + b'}'
            live = json.loads(live_json.decode('utf-8'))
            if is_game_live_snapshot(live):
                validate(live)
                if world_links(live) == self.world_links:
                    self._set_snapshot(snapshot_json, live_json, self.world_tail, self.world_links)
                    return

        boundary = snapshot_json.find(WORLD_START)
        if boundary >= 0:
            live_json = snapshot_json[:boundary] + b'}'
            try:
                live = json.loads(live_json.decode('utf-8'))
            except ValueError:
                live = None
            if is_game_live_snapshot(live):
                world_tail = snapshot_json[boundary:]
                world = json.loads((b'{' + world_tail[1:]).decode('utf-8'))
                if tuple(world) == WORLD_FIELDS:
                    validate({**live, **world})
                    self._set_snapshot(snapshot_json, live_json, world_tail, world_links(live))
                    return

        validate(json.loads(snapshot_json.decode('utf-8')))
        self._set_snapshot(snapshot_json)

    def _read_split(self, live):
        revision = live.pop('worldRevision', None)
        changes = live.pop('featureChanges', None)
        if live.pop('storageVersion') != 1 or not isinstance(revision, str) or not isinstance(changes, dict):
            raise ValueError('Invalid split snapshot')
        world = self.static_world
        if world is None or world['worldRevision'] != revision:
            with self.snapshot.with_name(self.snapshot.name + '.world.json').open('rb') as f:
                raw = f.read(MAX_BODY + 1)
            if len(raw) > MAX_BODY:
                raise ValueError('Static snapshot exceeds 32 MiB')
            world = json.loads(raw)
        if (not isinstance(world, dict) or world.get('storageVersion') != 1
                or world.get('worldRevision') != revision or world.get('worldSeed') != live.get('worldSeed')
                or any(k not in world for k in ('buildingCatalog', 'worldMap', 'features'))
                or not isinstance(world['features'], list)):
            raise ValueError('Static and live world revisions do not match')
        live['buildingCatalog'] = world['buildingCatalog']
        for group in ('cities', 'districts'):
            areas = world.get(group)
            items = live.get(group)
            if (not isinstance(areas, dict) or not isinstance(items, list)
                    or any(not isinstance(item, dict) or not isinstance(item.get('id'), str)
                           or not isinstance(areas.get(item['id']), dict) for item in items)):
                raise ValueError('Invalid administrative area references')
            live[group] = [{**areas[item['id']], **item} for item in items]
        validate(live)
        links = world_links(live)
        live_json = json.dumps(live, ensure_ascii=False, separators=(',', ':')).encode()
        tail = self.world_tail
        if world is not self.static_world or changes != self.feature_changes or links != self.world_links or tail is None:
            features = world['features'].copy()
            for key, patch in changes.items():
                if not key.isascii() or not key.isdecimal() or int(key) >= len(features) or not isinstance(patch, dict):
                    raise ValueError('Invalid feature change')
                i = int(key)
                base = features[i]
                if not isinstance(base, dict):
                    raise ValueError('Invalid static feature')
                fields = ('damage',) if base.get('kind') == 'building' else ('discovered', 'inspected', 'studied', 'resourceTaken')
                if set(patch) != {*fields, 'developmentStage'} or any(type(patch[k]) is not type(base.get(k)) for k in patch):
                    raise ValueError('Invalid live feature fields')
                features[i] = {**base, **patch}
            geometry = {'features': features, 'worldMap': world['worldMap']}
            validate({**live, **geometry})
            tail = b',' + json.dumps(geometry, ensure_ascii=False, separators=(',', ':')).encode()[1:]
        self._set_snapshot(None, live_json, tail, links)
        self.static_world = world
        self.feature_changes = changes

    def read(self, known_world_revision=None):
        with self.lock:
            try:
                stat = self.snapshot.stat()
                signature = (stat.st_mtime_ns, stat.st_size)
                if signature != self.signature:
                    if stat.st_size > MAX_BODY:
                        raise ValueError('snapshot exceeds 32 MiB')
                    with self.snapshot.open('rb') as source:
                        snapshot_json = source.read(MAX_BODY + 1)
                    if len(snapshot_json) > MAX_BODY:
                        raise ValueError('snapshot exceeds 32 MiB')
                    self._read_snapshot(snapshot_json)
                    self.signature = signature
            except FileNotFoundError:
                pass
            except (OSError, ValueError) as exc:
                if self.error != str(exc):
                    self.error = str(exc)
                    self._invalidate_responses()
            if self.world_revision is not None and known_world_revision == self.world_revision:
                if self.live_response is None:
                    self.live_response = self._encode_response(self.live_json)
                return self.live_response, f'{self.etag[:-1]}-live"', self.world_revision, True
            if self.response is None:
                snapshot = self.snapshot_json
                if snapshot is None:
                    snapshot = self.live_json[:-1] + self.world_tail
                self.response = self._encode_response(snapshot)
            return self.response, self.etag, self.world_revision, False


def handler_for(state):
    class Handler(BaseHTTPRequestHandler):
        def reply(self, status, body, content_type='application/json; charset=utf-8',
                  etag=None, world_revision=None, cached_world=False):
            self.send_response(status)
            self.send_header('Cache-Control', 'no-store')
            if etag is not None:
                self.send_header('ETag', etag)
                self.send_header('Vary', WORLD_HEADER)
            if world_revision is not None:
                self.send_header(WORLD_HEADER, world_revision)
            if cached_world:
                self.send_header('X-World-Cached', '1')
            if body is not None:
                self.send_header('Content-Type', content_type)
                self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            if body is not None:
                self.wfile.write(body)

        def do_GET(self):
            if self.path == '/api/health':
                self.reply(200, json.dumps({
                    'service': 'reascend-monitor',
                    'gameSnapshotVersion': GAME_SNAPSHOT_VERSION,
                    'acceptsIndividualHomes': True,
                    'acceptsPhaseOneShops': True,
                    'acceptsRebuildMap': True,
                    'splitStorageVersion': 1,
                    'snapshotPath': str(state.snapshot.resolve()),
                }).encode())
            elif self.path == '/api/snapshot':
                body, etag, world_revision, cached_world = state.read(self.headers.get(WORLD_HEADER))
                validators = {value.strip() for value in self.headers.get('If-None-Match', '').split(',')}
                if etag in validators or f'W/{etag}' in validators or '*' in validators:
                    self.reply(304, None, etag=etag, world_revision=world_revision, cached_world=cached_world)
                else:
                    self.reply(200, body, etag=etag, world_revision=world_revision, cached_world=cached_world)
            elif self.path in ('/', '/index.html'):
                self.reply(200, Path(__file__).with_name('index.html').read_bytes(), 'text/html; charset=utf-8')
            elif self.path == '/map.js':
                self.reply(200, Path(__file__).with_name('map.js').read_bytes(), 'text/javascript; charset=utf-8')
            else:
                self.reply(404, b'{"error":"not found"}')

        def do_POST(self):
            if self.path != '/api/snapshot':
                self.reply(404, b'{"error":"not found"}')
                return
            # No cross-origin browser writes; external local senders can POST JSON.
            if self.headers.get('Origin') not in (None, f'http://127.0.0.1:{self.server.server_port}', f'http://localhost:{self.server.server_port}'):
                self.reply(403, b'{"error":"origin rejected"}')
                return
            try:
                if self.headers.get('Content-Type', '').split(';')[0] != 'application/json':
                    raise ValueError('Content-Type application/json required')
                size = int(self.headers.get('Content-Length', '0'))
                if not 0 < size <= MAX_BODY:
                    raise ValueError('body required, max 32 MiB')
                snapshot_json = self.rfile.read(size)
                validate(json.loads(snapshot_json.decode('utf-8'), parse_constant=lambda _: (_ for _ in ()).throw(ValueError('nonfinite number'))))
                state.post(snapshot_json)
                self.reply(200, b'{"ok":true}')
            except (ValueError, UnicodeError) as exc:
                self.reply(400, json.dumps({'error': str(exc)}).encode())

        def log_message(self, fmt, *args):
            if args and '/api/snapshot' in str(args[0]):
                return
            super().log_message(fmt, *args)
    return Handler


def existing_monitor(port, snapshot):
    try:
        # Under load the local server may accept a connection but miss the
        # first deadline. Retry transient failures once, never a wrong identity.
        for timeout in (0.5, 1.5):
            try:
                with urllib.request.urlopen(f'http://127.0.0.1:{port}/api/health', timeout=timeout) as response:
                    health = json.load(response)
                break
            except OSError as exc:
                reason = getattr(exc, 'reason', exc)
                if not isinstance(reason, (TimeoutError, ConnectionResetError, ConnectionAbortedError)):
                    return False
        else:
            return False
        return (isinstance(health, dict) and health.get('service') == 'reascend-monitor'
                and health.get('gameSnapshotVersion') == GAME_SNAPSHOT_VERSION
                and health.get('acceptsRebuildMap') is True
                and health.get('splitStorageVersion') == 1
                and isinstance(health.get('snapshotPath'), str)
                and Path(health['snapshotPath']).resolve() == snapshot.resolve())
    except (OSError, ValueError):
        return False


def open_when_ready(port, snapshot):
    for _ in range(50):
        if existing_monitor(port, snapshot):
            webbrowser.open(f'http://127.0.0.1:{port}/', new=2)
            return
        time.sleep(0.1)


def prepare_monitor(ports, snapshot, reuse_existing):
    if reuse_existing:
        for port in ports:
            if port and existing_monitor(port, snapshot):
                return None, port

    state = State(snapshot)
    error = OSError('no monitoring ports configured')
    for port in ports:
        try:
            server = MonitorServer(('127.0.0.1', port), handler_for(state))
            return server, server.server_port
        except OSError as exc:
            error = exc
            # Another game launch may have claimed the same port after the probe.
            if reuse_existing and existing_monitor(port, snapshot):
                return None, port
    raise error


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', type=int)
    parser.add_argument('--snapshot', type=Path, default=ROOT / 'monitoring-snapshot.json')
    parser.add_argument('--open-browser', action='store_true', help='open the dashboard after the server is ready')
    parser.add_argument('--reuse-existing', action='store_true', help='reuse a monitoring server for the same snapshot')
    args = parser.parse_args()
    if args.port is not None:
        ports = (args.port,)
    else:
        ports = DEFAULT_PORTS if args.reuse_existing else (DEFAULT_PORT,)
    try:
        server, port = prepare_monitor(ports, args.snapshot, args.reuse_existing)
    except OSError as exc:
        print(f'Monitoring server could not start on any port in {list(ports)}: {exc}', flush=True)
        return 1
    if server is None:
        if args.open_browser:
            webbrowser.open(f'http://127.0.0.1:{port}/', new=2)
        return
    print(f'Monitor: http://127.0.0.1:{port}/  |  JSON: {args.snapshot}', flush=True)
    if args.open_browser:
        threading.Thread(target=open_when_ready, args=(port, args.snapshot), daemon=True).start()
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


if __name__ == '__main__':
    raise SystemExit(main())
