import copy
import json
import tempfile
import threading
import unittest
from unittest.mock import patch
import urllib.error
import urllib.request
from pathlib import Path
from http.server import ThreadingHTTPServer
from server import State, handler_for, validate, existing_monitor, open_when_ready, prepare_monitor, main


SAMPLE = {'schemaVersion': 1, 'type': 'snapshot', 'counts': {'npcs': 1, 'monsters': 1},
          'cities': [{'id': 'city-0', 'name': '첫 도시', 'hostileTo': None}],
          'npcs': [{'id': 'npc-0', 'cityId': 'city-0', 'knownNews': ['따옴표 "소식"\n새 줄'], 'hostileTo': ['player']}],
          'events': [{'id': 'event-0', 'cityId': 'city-0', 'message': '지원 완료'}]}

GAME_CATEGORIES = ['생활']*14 + ['공공·안전']*6 + ['산업']*11 + ['연구']*4 + ['기반·통신']*5
GAME_CATALOG = [{'typeId': i, 'name': f'건물 {i}', 'category': category, 'modelSlug': f'model_{i}'}
                for i, category in enumerate(GAME_CATEGORIES)]
GAME = dict(SAMPLE, schemaVersion=2, source='game', buildingCatalog=GAME_CATALOG,
            districts=[{'id': 'district-0', 'cityId': 'city-0'}],
            features=[{'id': 'facility-0', 'cityId': 'city-0', 'districtId': 'district-0',
                       'kind': 'facility', 'name': '청하 독립 주거동', 'typeId': 0, 'type': '건물 0',
                       'category': '생활', 'modularModel': {'slug': 'model_0'},
                       'address': '청하구 1번길', 'position': {'x': 1, 'y': 2}}],
            worldMap={'minX': -1, 'minY': -1, 'maxX': 1, 'maxY': 1, 'step': 1, 'rows': ['rrr']})


class ReceiverTests(unittest.TestCase):
    def test_split_snapshot_revisions_and_reversible_feature_changes(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'monitor.json'
            state = State(path)
            feature = dict(GAME['features'][0], discovered=False, inspected=False, studied=False,
                           resourceTaken=0, developmentStage='폐허')
            static = dict(storageVersion=1, worldRevision='a', worldSeed=42, buildingCatalog=GAME_CATALOG,
                          cities={'city-0': {'name': '첫 도시'}}, districts={'district-0': {'cityId': 'city-0'}},
                          features=[feature], worldMap=GAME['worldMap'])
            world_path = path.with_name(path.name + '.world.json')
            world_path.write_text(json.dumps(static))
            live = {k: v for k, v in GAME.items() if k not in ('features', 'worldMap', 'buildingCatalog')}
            live['cities'] = [{'id': 'city-0', 'hostileTo': None}]
            live['districts'] = [{'id': 'district-0'}]
            live.update(storageVersion=1, worldRevision='a', worldSeed=42, featureChanges={})
            def publish():
                path.write_text(json.dumps(live))
                return json.loads(state.read()[0])
            self.assertEqual(publish()['snapshot']['features'], [feature])
            self.assertEqual(json.loads(state.read()[0])['snapshot']['districts'], GAME['districts'])
            revision = state.world_revision
            patch = dict(discovered=True, inspected=True, studied=False, resourceTaken=1, developmentStage='복구')
            live['featureChanges'] = {'0': patch}
            self.assertEqual(publish()['snapshot']['features'], [{**feature, **patch}])
            self.assertNotEqual(revision, state.world_revision)
            self.assertTrue(state.read(state.world_revision)[3])
            live['featureChanges'] = {}
            self.assertEqual(publish()['snapshot']['features'], [feature])
            live.update(worldRevision='different-world', worldSeed=43)
            result = publish()
            self.assertIsNotNone(result['error'])
            self.assertEqual(result['snapshot']['worldSeed'], 42)
            static.update(worldRevision='different-world', worldSeed=43)
            world_path.write_text(json.dumps(static))
            self.assertEqual(state.read()[0].count(b'"worldSeed":43'), 1)

    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.path = Path(self.directory.name) / 'snapshot.json'
        self.state = State(self.path)
        self.server = ThreadingHTTPServer(('127.0.0.1', 0), handler_for(self.state))
        self.worker = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.worker.start()
        self.url = f'http://127.0.0.1:{self.server.server_port}/api/snapshot'

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        self.worker.join()
        self.directory.cleanup()

    def post(self, data, origin=None):
        headers = {'Content-Type': 'application/json'}
        if origin:
            headers['Origin'] = origin
        req = urllib.request.Request(self.url, json.dumps(data).encode(), headers)
        return urllib.request.urlopen(req)

    def read(self):
        with urllib.request.urlopen(self.url) as response:
            return json.load(response)

    def write_game(self, data):
        self.path.write_text(json.dumps(data, ensure_ascii=False, separators=(',', ':')), encoding='utf-8')

    def test_post_roundtrip_and_rejection_preserves_state(self):
        self.assertIsNone(self.read()['snapshot'])
        with self.post(SAMPLE) as response:
            self.assertEqual(response.status, 200)
        self.assertEqual(self.read()['snapshot'], SAMPLE)
        invalid = copy.deepcopy(SAMPLE)
        invalid['npcs'][0]['cityId'] = 'missing'
        with self.assertRaises(urllib.error.HTTPError) as error:
            self.post(invalid)
        self.assertEqual(error.exception.code, 400)
        error.exception.close()
        self.assertEqual(self.read()['snapshot'], SAMPLE)
        with self.assertRaises(urllib.error.HTTPError) as error:
            self.post(SAMPLE, 'https://example.com')
        self.assertEqual(error.exception.code, 403)
        error.exception.close()

    def test_file_bridge_and_malformed_file(self):
        self.path.write_text(json.dumps(SAMPLE), encoding='utf-8')
        self.assertEqual(self.read()['snapshot'], SAMPLE)
        self.path.write_text('{broken', encoding='utf-8')
        self.assertEqual(self.read()['snapshot'], SAMPLE)
        self.assertTrue(self.read()['error'])
        self.path.unlink()
        self.assertEqual(self.read()['snapshot'], SAMPLE)

    def test_conditional_poll_tracks_file_post_and_error_changes(self):
        self.path.write_bytes(json.dumps(SAMPLE, ensure_ascii=False, indent=2).encode('utf-8'))
        with urllib.request.urlopen(self.url) as response:
            first_tag = response.headers['ETag']
            body = response.read()
            self.assertEqual(int(response.headers['Content-Length']), len(body))
            self.assertEqual(json.loads(body)['snapshot'], SAMPLE)
        self.assertTrue(first_tag)
        request = urllib.request.Request(self.url, headers={'If-None-Match': first_tag})
        with self.assertRaises(urllib.error.HTTPError) as error:
            urllib.request.urlopen(request)
        with error.exception as response:
            self.assertEqual(response.code, 304)
            self.assertEqual(response.headers['ETag'], first_tag)
            self.assertEqual(response.read(), b'')
        self.path.write_bytes(b'{broken')
        with urllib.request.urlopen(request) as response:
            failed_tag = response.headers['ETag']
            self.assertNotEqual(failed_tag, first_tag)
            data = json.load(response)
            self.assertEqual(data['snapshot'], SAMPLE)
            self.assertTrue(data['error'])
        self.path.unlink()
        new_snapshot = dict(SAMPLE, source='external')
        with self.post(new_snapshot):
            pass
        request = urllib.request.Request(self.url, headers={'If-None-Match': failed_tag})
        with urllib.request.urlopen(request) as response:
            self.assertNotEqual(response.headers['ETag'], failed_tag)
            data = json.load(response)
            self.assertEqual(data['snapshot'], new_snapshot)
            self.assertIsNone(data['error'])

    def test_dashboard_reuses_validated_world_and_delivers_live_changes(self):
        first = {'worldSeconds': 1, **GAME}
        self.write_game(first)
        with urllib.request.urlopen(self.url) as response:
            revision = response.headers['X-World-Revision']
            self.assertTrue(revision)
            self.assertIsNone(response.headers['X-World-Cached'])
            self.assertEqual(json.load(response)['snapshot'], first)
        next_frame = {'worldSeconds': 42, **GAME}
        self.write_game(next_frame)
        request = urllib.request.Request(self.url, headers={'X-World-Revision': revision})
        with patch('server.validate', wraps=validate) as validation:
            with urllib.request.urlopen(request) as response:
                live_tag = response.headers['ETag']
                self.assertEqual(response.headers['X-World-Revision'], revision)
                self.assertEqual(response.headers['X-World-Cached'], '1')
                self.assertEqual(json.load(response)['snapshot'],
                                 {k: v for k, v in next_frame.items() if k not in ('features', 'worldMap')})
            validation.assert_called_once()
            self.assertNotIn('features', validation.call_args.args[0])
        self.assertEqual(self.read()['snapshot'], next_frame)
        request.add_header('If-None-Match', live_tag)
        with self.assertRaises(urllib.error.HTTPError) as error:
            urllib.request.urlopen(request)
        with error.exception as response:
            self.assertEqual(response.code, 304)
            self.assertEqual(response.headers['X-World-Revision'], revision)

    def test_dashboard_revalidates_changed_world_and_related_ids(self):
        data = copy.deepcopy(GAME)
        self.write_game(data)
        with urllib.request.urlopen(self.url) as response:
            old_revision = response.headers['X-World-Revision']
        data['features'][0]['name'] = '복구된 공공도서관'
        self.write_game(data)
        with urllib.request.urlopen(urllib.request.Request(
                self.url, headers={'X-World-Revision': old_revision})) as response:
            revision = response.headers['X-World-Revision']
            self.assertNotEqual(revision, old_revision)
            self.assertIsNone(response.headers['X-World-Cached'])
            self.assertEqual(json.load(response)['snapshot'], data)
        invalid_feature = copy.deepcopy(data)
        del invalid_feature['features'][0]['category']
        self.write_game(invalid_feature)
        rejected = self.read()
        self.assertTrue(rejected['error'])
        self.assertEqual(rejected['snapshot'], data)
        invalid = copy.deepcopy(data)
        invalid['cities'].append({'id': 'city-1'})
        invalid['districts'][0]['cityId'] = 'city-1'
        self.write_game(invalid)
        with urllib.request.urlopen(urllib.request.Request(
                self.url, headers={'X-World-Revision': revision})) as response:
            rejected = json.load(response)
            self.assertTrue(rejected['error'])
            self.assertEqual(rejected['snapshot']['districts'], data['districts'])
        with self.post(SAMPLE):
            pass
        with urllib.request.urlopen(urllib.request.Request(
                self.url, headers={'X-World-Revision': revision})) as response:
            self.assertIsNone(response.headers['X-World-Revision'])
            self.assertIsNone(response.headers['X-World-Cached'])
            self.assertEqual(json.load(response)['snapshot'], SAMPLE)

    def test_game_export(self):
        exported = Path(__file__).resolve().parents[2] / 'Debug/monitoring-test.json'
        if not exported.exists():
            self.skipTest('run tests/run-exploration-tests.cmd first')
        data = validate(json.loads(exported.read_text(encoding='utf-8')))
        self.assertEqual(len(data['cities']), 10)
        self.assertEqual(data['counts']['monsters'], 87)
        self.assertEqual(len(data['enemies']), 87)
        self.assertEqual({e['role'] for e in data['enemies']}, {'시설 경비', '순찰 경비'})
        self.assertTrue({e['id'] for e in data['enemies']}.isdisjoint(n['id'] for n in data['npcs']))
        for district in data['districts']:
            self.assertEqual(sum(e['districtId'] == district['id'] for e in data['enemies']), district['monsterCount'])
        self.assertTrue(any('"news"\nline\\path' in news for npc in data['npcs'] for news in npc['knownNews']))
        self.assertTrue(any(event['type'] == 'knowledge_shared' for event in data['events']))
        self.assertEqual(sorted(d['monsterCount'] for d in data['districts']), [3] * 29)
        for city in data['cities']:
            self.assertEqual(city['monsterCount'], sum(d['monsterCount'] for d in data['districts'] if d['cityId'] == city['id']))
        self.assertEqual(sum(d['npcCount'] for d in data['districts']), len(data['npcs']))
        self.assertEqual(sum(d['monsterCount'] for d in data['districts']), data['counts']['monsters'])
        self.assertIn(data['player']['districtId'], {d['id'] for d in data['districts']})
        self.assertIsNone(data['player']['interiorId'])
        self.assertIsNone(data['player']['floor'])
        self.assertEqual(data['player']['elevationMeters'], 0)
        self.assertTrue(data['developerMode'])
        terrain = data['worldMap']
        row_count = (terrain['maxY'] - terrain['minY']) // terrain['step'] + 1
        self.assertEqual(len(terrain['rows']), row_count)
        self.assertTrue(all('bounds' in region for region in data['cities'] + data['districts']))
        self.assertEqual({f['typeId'] for f in data['features']}, set(range(40)) - {1, 3, 16, 30, 39})
        market_shops = [f for f in data['features'] if '옛 장터' in f['name']]
        self.assertEqual(len(market_shops), 29)
        self.assertEqual(len({f['districtId'] for f in market_shops}), 29)
        self.assertTrue(all(f['typeId'] == 2 and '장부' in f['researchMaterial'] for f in market_shops))
        self.assertEqual({f['modularModel']['slug'] for f in data['features']},
                         {entry['modelSlug'] for entry in data['buildingCatalog']})
        self.assertTrue(any(f['kind'] == 'facility' and not f['discovered'] and f['name'] and f['type'] != '유형 미확인' for f in data['features']))
        self.assertEqual(sum(d['buildingCount'] + d['facilityCount'] for d in data['districts']), len(data['features']))
        self.assertEqual(len({f['interior']['id'] for f in data['features']}), len(data['features']))
        interiors = [f['interior'] for f in data['features']]
        statuses = {interior['status'] for interior in interiors}
        self.assertIn('available', statuses)
        self.assertLessEqual(statuses, {'available', 'planned'})
        self.assertTrue(all(not interior['generated'] and
                            interior['entryEnabled'] == (interior['status'] == 'available')
                            for interior in interiors))
        self.assertTrue(all(set(('x', 'y', 'facingX', 'facingY')) <= set(f['entrance']) for f in data['features']))
        self.path.write_bytes(exported.read_bytes())
        received = self.read()
        self.assertIsNotNone(received['snapshot'])
        self.assertEqual(len(received['snapshot']['features']), len(data['features']))
        self.assertEqual(len(received['snapshot']['worldMap']['rows']), row_count)

    def test_legacy_and_mismatched_game_buildings_are_rejected(self):
        with self.assertRaisesRegex(ValueError, 'unsupported snapshot version'):
            validate(dict(GAME, schemaVersion=1))
        for change in ({'typeId': 40}, {'type': '폐상점'}, {'modularModel': {'slug': 'legacy_facade'}}):
            data = copy.deepcopy(GAME)
            data['features'][0].update(change)
            with self.assertRaisesRegex(ValueError, 'must match the building catalog'):
                validate(data)

    def test_developer_payload_validation(self):
        data = copy.deepcopy(SAMPLE)
        data['districts'] = [{'id': 'district-0', 'cityId': 'city-0'}]
        data['features'] = [{'id': 'facility-0', 'cityId': 'city-0', 'districtId': 'district-0', 'kind': 'facility',
                             'name': '청하 공공도서관', 'type': '공공도서관', 'category': '교육', 'address': '청하구 1번길', 'position': {'x': 1, 'y': 2}}]
        data['worldMap'] = {'minX': -1, 'minY': -1, 'maxX': 1, 'maxY': 1, 'step': 1, 'rows': ['rrr', 'wfw', 'aaa']}
        self.assertEqual(validate(data), data)
        data['features'][0]['position']['x'] = float('nan')
        with self.assertRaises(ValueError):
            validate(data)
        data['features'][0]['position']['x'] = 1
        data['worldMap']['rows'][0] = 'broken'
        with self.assertRaises(ValueError):
            validate(data)

    def test_region_bounds(self):
        data = copy.deepcopy(SAMPLE)
        data['cities'][0]['bounds'] = {'minX': -10, 'minY': -20, 'maxX': 10, 'maxY': 20}
        data['districts'] = [{'id': 'district-0', 'cityId': 'city-0',
                              'bounds': {'minX': -10, 'minY': -20, 'maxX': 0, 'maxY': 20}}]
        self.assertEqual(validate(data), data)
        data['cities'][0]['bounds']['maxX'] = float('nan')
        with self.assertRaises(ValueError):
            validate(data)
        data['cities'][0]['bounds']['maxX'] = 10
        data['districts'][0]['bounds']['maxX'] = -11
        with self.assertRaises(ValueError):
            validate(data)

    def test_district_references(self):
        data = copy.deepcopy(SAMPLE)
        data['districts'] = [{'id': 'district-0', 'cityId': 'city-0'}]
        data['player'] = {'districtId': 'district-0', 'cityId': 'city-0'}
        data['npcs'][0]['districtId'] = 'district-0'
        self.assertEqual(validate(data), data)
        data['player']['districtId'] = 'missing'
        with self.assertRaises(ValueError):
            validate(data)
        data['player'] = {'districtId': None, 'cityId': None}
        self.assertEqual(validate(data), data)
        data['npcs'][0]['districtId'] = 'missing'
        with self.assertRaises(ValueError):
            validate(data)

    def test_monitor_retries_transient_probe_only(self):
        port = self.server.server_port
        request = urllib.request.urlopen
        with patch('server.urllib.request.urlopen', side_effect=[
                urllib.error.URLError(TimeoutError()), request(self.url.replace('/snapshot', '/health'))]) as probe:
            self.assertTrue(existing_monitor(port, self.path))
            self.assertEqual(probe.call_count, 2)
        with patch('server.urllib.request.urlopen', side_effect=TimeoutError()) as probe:
            self.assertFalse(existing_monitor(port, self.path))
            self.assertEqual(probe.call_count, 2)
        with patch('server.urllib.request.urlopen', wraps=request) as probe:
            self.assertFalse(existing_monitor(port, self.path.with_name('other.json')))
            self.assertEqual(probe.call_count, 1)

    def test_automatic_open_and_server_reuse(self):
        port = self.server.server_port
        self.assertTrue(existing_monitor(port, self.path))
        self.assertFalse(existing_monitor(port, self.path.with_name('other.json')))
        with patch('server.webbrowser.open') as browser:
            open_when_ready(port, self.path)
            browser.assert_called_once_with(f'http://127.0.0.1:{port}/', new=2)
        with patch('sys.argv', ['server.py', '--port', str(port), '--snapshot', str(self.path), '--open-browser', '--reuse-existing']), patch('server.webbrowser.open') as browser:
            main()
            browser.assert_called_once_with(f'http://127.0.0.1:{port}/', new=2)

    def test_legacy_listener_for_same_file_is_not_reused(self):
        snapshot = self.path.resolve()
        current_handler = self.server.RequestHandlerClass

        class LegacyHandler(current_handler):
            def do_GET(self):
                if self.path == '/api/health':
                    self.reply(200, json.dumps({'service': 'reascend-monitor',
                                                'gameSnapshotVersion': 2,
                                                'acceptsIndividualHomes': True,
                                                'snapshotPath': str(snapshot)}).encode())
                else:
                    super().do_GET()

        self.server.RequestHandlerClass = LegacyHandler
        legacy_port = self.server.server_port
        self.assertFalse(existing_monitor(legacy_port, snapshot))
        self.write_game(GAME)
        server, port = prepare_monitor((legacy_port, 0), snapshot, reuse_existing=True)
        self.assertIsNotNone(server)
        with server:
            self.assertNotEqual(port, legacy_port)
            worker = threading.Thread(target=server.serve_forever, daemon=True)
            worker.start()
            try:
                self.assertTrue(existing_monitor(port, snapshot))
                self.assertEqual(prepare_monitor((legacy_port, port), snapshot, True), (None, port))
                with urllib.request.urlopen(f'http://127.0.0.1:{port}/api/snapshot') as response:
                    self.assertEqual(json.load(response)['snapshot']['features'], GAME['features'])
            finally:
                server.shutdown()
                worker.join()


if __name__ == '__main__':
    unittest.main()
