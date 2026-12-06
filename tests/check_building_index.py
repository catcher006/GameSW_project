"""Check the packaged model index from a Visual Studio developer prompt on Windows."""
import argparse
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import time
import zipfile

PROBE = r"""
#define NOMINMAX
#include "BuildingMapMetadata.h"
#include <chrono>
int main() {
    IO_COUNTERS before{},after{};
    GetProcessIoCounters(GetCurrentProcess(),&before);
    auto start=std::chrono::steady_clock::now();
    auto records=BuildingMapMetadata::ReadMapRecords();
    const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    GetProcessIoCounters(GetCurrentProcess(),&after);
    std::cout << "SAMPLE " << ms << ' ' << (after.ReadTransferCount-before.ReadTransferCount) << '\n';
    for(int id=0;id<ModularBuildings::ModelCount;++id) {
        const auto& r=records[id];
        std::cout << "MODEL " << id << ' ' << r.present << ' ' << r.enterable << ' ' << r.bytes << ' '
            << r.bounds.minimum.x << ' ' << r.bounds.maximum.x << ' ' << ModularBuildings::AssetPath(id) << '\n';
    }
}
"""


def verify(package, work, output):
    work.mkdir(parents=True, exist_ok=False)
    include = Path(__file__).resolve().parents[1] / 'SimpleGame'
    source = work / 'probe.cpp'
    source.write_text(PROBE, encoding='utf-8')
    exe = work / 'probe.exe'
    subprocess.run(['cl', '/nologo', '/EHsc', '/O2', '/MT', '/utf-8', '/std:c++14',
                    '/I' + str(include), str(source), str(include/'ModularBuildingModel.cpp'), str(include/'ModularBuildingData.cpp'), '/Fe' + str(exe)], cwd=work, check=True)
    baker = work / 'baker.exe'
    subprocess.run(['cl', '/nologo', '/EHsc', '/O2', '/MT', '/utf-8', '/std:c++17',
                    str(include.parent/'tools/build_building_map_metadata.cpp'), str(include/'ModularBuildingModel.cpp'), str(include/'ModularBuildingData.cpp'), '/Fe' + str(baker)],
                   cwd=work, check=True)
    local = work / 'profile'
    local.mkdir()
    empty = work / 'empty-cwd'
    empty.mkdir()
    env = dict(os.environ, LOCALAPPDATA=str(local))
    index = Path('Assets/Models/building-map-v1.bin')
    install = work / 'normal'
    if package.is_dir():
        paths = [index, *[p.relative_to(package) for p in (package / 'Assets/Models').rglob('*.lfbm')]]
        archive = work / 'models.zip'
        with zipfile.ZipFile(archive, 'x') as z:
            for name in paths:
                dest = install / name
                dest.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(package / name, dest)
                z.write(dest, name)
    else:
        archive = package
        with zipfile.ZipFile(archive) as z:
            paths = [Path(n) for n in z.namelist() if n.endswith('.lfbm') or n == index.as_posix()]
            for name in paths:
                dest = Path(z.extract(name.as_posix(), install))
                # Restore the available ZIP modification times for the normal-copy comparison.
                stamp = time.mktime(z.getinfo(name.as_posix()).date_time + (0, 0, -1))
                os.utime(dest, (stamp, stamp))
    assert len(paths) == 41 and (install / index).is_file()
    shutil.copy2(exe, install / exe.name)
    samples = {}

    def sample(name, cwd=None):
        p = subprocess.run([str(install / exe.name)], cwd=cwd or install, env=env,
                           capture_output=True, text=True, errors='replace', check=True)
        rows = [s.split() for s in p.stdout.splitlines()]
        ms, read = next(r[1:] for r in rows if r[0] == 'SAMPLE')
        models = {int(i): [int(present), int(interior), int(size), lo, hi, path]
                  for tag, i, present, interior, size, lo, hi, path in (r for r in rows if r[0] == 'MODEL')}
        assert len(models) == 42
        samples[name] = {'ms': float(ms), 'process_read_bytes': int(read),
                         'indexed': sum(bool(r[2]) for r in models.values()),
                         'present': sum(r[0] for r in models.values())}
        return models

    baseline = sample('normal-first')
    assert samples['normal-first']['indexed'] == 42
    assert sample('normal-repeat') == baseline
    install = work / 'extracted'
    with zipfile.ZipFile(archive) as z:
        for name in paths:
            z.extract(name.as_posix(), install)
    shutil.copy2(exe, install / exe.name)
    assert sample('zip-extracted') == baseline
    assert sample('other-cwd', empty) == baseline
    moved = work / 'relocated-\U0001f3e1'
    assert install.resolve().parent == moved.resolve().parent == work.resolve()
    install.rename(moved)
    install = moved
    assert sample('relocated', empty) == baseline
    model = min((install / 'Assets/Models').rglob('*.lfbm'), key=lambda p: p.stat().st_size)
    name = model.relative_to(install).as_posix()
    affected = [i for i, r in baseline.items() if r[5] == name]
    assert affected
    original = model.read_bytes()
    modified = model.stat().st_mtime_ns + 5_000_000_000
    os.utime(model, ns=(modified, modified))
    assert sample('timestamp-only', empty) == baseline
    assert sample('timestamp-repeat', empty) == baseline
    # Last float is AO in LFBM2. Change its valid value, keeping size and previous mtime.
    assert original[:8] == b'LFBM\x02\x00\x00\x00'
    old = struct.unpack_from('<f', original, len(original)-4)[0]
    model.write_bytes(original[:-4] + struct.pack('<f', 0.5 if old != 0.5 else 0.25))
    os.utime(model, ns=(modified, modified))
    changed = sample('same-size-same-mtime-edit', empty)
    assert all(changed[i] == row for i, row in baseline.items() if i not in affected)
    assert all(changed[i][0] == 1 and changed[i][2] == 0 for i in affected)
    model.write_bytes(b'BAD!')
    broken = sample('invalid-model', empty)
    assert all(broken[i][0] == 0 for i in affected)
    baked = work/'generated'/index.name
    baked.parent.mkdir()
    baked.write_bytes(b'previous valid output')
    refused = subprocess.run([baker, baked], cwd=install, env=env, capture_output=True)
    assert refused.returncode and b'Cannot index invalid building model' in refused.stderr
    assert baked.read_bytes() == b'previous valid output'
    model.write_bytes(original)
    subprocess.run([baker, baked], cwd=install, env=env, check=True)
    assert baked.read_bytes() == (install/index).read_bytes()
    assert sample('restored-model') == baseline
    for path in (local / 'Reascend').glob('building-index-*.cache'):
        with path.open('r+b') as f:
            f.seek(-1, 2)
            byte = f.read(1)
            f.seek(-1, 2)
            f.write(bytes([byte[0] ^ 1]))
    assert sample('corrupt-verification-cache') == baseline
    assert sample('repaired-verification-cache') == baseline
    metadata = install / index
    with metadata.open('r+b') as f:
        f.seek(12)
        byte = f.read(1)
        f.seek(12)
        f.write(bytes([byte[0] ^ 1]))
    broken = sample('corrupt-index', empty)
    assert samples['corrupt-index']['indexed'] == 0
    assert all(row[:2]+row[3:] == baseline[i][:2]+baseline[i][3:] for i, row in broken.items())
    metadata.rename(metadata.with_suffix('.missing'))
    assert sample('missing-index', empty) == broken
    total = sum(r[2] for i, r in baseline.items() if i < 40)
    for key in ['normal-first', 'zip-extracted', 'corrupt-verification-cache']:
        assert samples[key]['process_read_bytes'] >= total
    for key in ['normal-repeat', 'other-cwd', 'relocated', 'timestamp-repeat', 'repaired-verification-cache']:
        assert samples[key]['process_read_bytes'] < total // 100
    assert samples['timestamp-only']['process_read_bytes'] >= len(original)
    output.parent.mkdir(exist_ok=True, parents=True)
    output.write_text(json.dumps({'models_bytes': total, 'edited': name, 'relocated_to': str(moved),
                                  'invalid_bake_preserved_output': True, 'valid_bake_identical': True,
                                  'samples': samples}, indent=2),
                      encoding='utf-8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('package', type=Path, help='Built package directory or distributable ZIP')
    parser.add_argument('work', type=Path, help='New scratch directory on NTFS')
    parser.add_argument('output', type=Path)
    a = parser.parse_args()
    verify(a.package.resolve(), a.work.resolve(), a.output.resolve())
