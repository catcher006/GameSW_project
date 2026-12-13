from pathlib import Path
import json
import re
import struct
import filecmp
import hashlib
import subprocess

ROOT = Path(__file__).resolve().parents[1]
EXPORTS = ROOT / "art" / "exports"
CATEGORIES = {
    "living-facilities": (1, 14, "Living"),
    "public-safety-facilities": (15, 6, "PublicSafety"),
    "industrial-facilities": (21, 11, "Industrial"),
    "research-facilities": (32, 4, "Research"),
    "infrastructure-communications": (36, 5, "Infrastructure"),
}

# Last tracked export snapshot before the intermediate assets were removed.
# Read only local Git and LFS objects. Never run a checkout or fetch over the network.
LAST_EXPORT = "ade08833614e6467d04d1b45567df4ae3f3abfb2"


def archived_file(path):
    key = path.relative_to(ROOT).as_posix()
    return subprocess.check_output(["git", "cat-file", "blob", f"{LAST_EXPORT}:{key}"], cwd=ROOT)


def archived_mesh(path, media):
    pointer = archived_file(path).decode("ascii").splitlines()
    if len(pointer) != 3 or not re.fullmatch(r"oid sha256:[0-9a-f]{64}", pointer[1]):
        raise ValueError(f"Expected an LFS pointer for {path}")
    digest = pointer[1].split(":")[1]
    cached = media / digest[:2] / digest[2:4] / digest
    if not cached.is_file():
        raise FileNotFoundError(f"Missing local LFS object for {path} ({digest})")
    checksum = hashlib.sha256()
    with cached.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            checksum.update(block)
    if pointer[2] != f"size {cached.stat().st_size}" or checksum.hexdigest() != digest:
        raise ValueError(f"Local LFS content mismatch for {path}")
    return cached


def glb_geometry(path):
    with path.open("rb") as source:
        magic, version, size, length, kind = struct.unpack("<4s4I", source.read(20))
        if (magic, version, size) != (b"glTF", 2, path.stat().st_size) or kind != 0x4E4F534A or length > size - 20:
            raise ValueError(f"Invalid GLB header or JSON chunk in {path}")
        gltf = json.loads(source.read(length))

    nodes = gltf["nodes"]
    pending = list(gltf["scenes"][gltf.get("scene", 0)]["nodes"])
    visited = set()
    mesh_nodes = 0
    triangles = 0
    while pending:
        index = pending.pop()
        if not 0 <= index < len(nodes) or index in visited:
            raise ValueError(f"Invalid scene node {index} in {path}")
        visited.add(index)
        node = nodes[index]
        pending.extend(node.get("children", []))
        if "mesh" not in node:
            continue
        mesh_nodes += 1
        mesh = node["mesh"]
        if not 0 <= mesh < len(gltf["meshes"]):
            raise ValueError(f"Invalid mesh index {mesh} in {path}")
        for primitive in gltf["meshes"][mesh]["primitives"]:
            accessor = primitive.get("indices", primitive["attributes"]["POSITION"])
            if not 0 <= accessor < len(gltf["accessors"]):
                raise ValueError(f"Invalid triangle accessor {accessor} in {path}")
            count = gltf["accessors"][accessor]["count"]
            if primitive.get("mode", 4) != 4 or count <= 0 or count % 3:
                raise ValueError(f"Expected a triangle list in {path}, mesh {mesh}")
            triangles += count // 3
    return mesh_nodes, triangles


def audit_runtime():
    """Validate shipped geometry independently of the original Blender export tree."""
    header = (ROOT / "SimpleGame" / "ModularBuildingModel.h").read_text(encoding="utf-8")
    slugs = re.findall(r'^        \{"([a-z_]+)",.*\},?$', header, re.M)
    assert len(slugs) == len(set(slugs)) == 40
    models = ROOT / "SimpleGame" / "Assets" / "Models"
    cursor = total = 0
    for directory in ("Living", "Industrial", "PublicSafety", "Research", "Infrastructure"):
        count = next(size for _, size, folder in CATEGORIES.values() if folder == directory)
        for slug in slugs[cursor:cursor + count]:
            file = models / directory / (slug + ".lfbm")
            with file.open("rb") as source:
                magic, version, parts, vertices = struct.unpack("<4sIII", source.read(16))
                assert magic == b"LFBM" and version in (1, 2), file
                assert parts and vertices and vertices % 3 == 0, file
                if version == 2:
                    materials, = struct.unpack("<I", source.read(4))
                    assert 1 <= materials <= 256, file
                    expected_size = 20 + 112 * materials + 88 * parts + 52 * vertices
                else:
                    expected_size = 16 + 84 * parts + 40 * vertices
                assert file.stat().st_size == expected_size, file
                total += vertices // 3
        cursor += count
    assert cursor == len(slugs)
    print(f"PASS: {cursor} runtime LFBM headers and byte counts, {total} triangles")


def main():
    model_header = (ROOT / "SimpleGame" / "ModularBuildingModel.h").read_text(encoding="utf-8")
    definitions = re.findall(r'^        \{"([a-z_]+)",.*\},?$', model_header, re.M)
    rules = json.loads((ROOT / "data" / "facility-balance.json").read_text(encoding="utf-8"))["facilities"]
    assert len(rules) == len(definitions) == 40
    media = None
    if not EXPORTS.exists():
        print(f"Source exports absent. Comparing against archived Git/LFS snapshot {LAST_EXPORT}.", flush=True)
        metadata = subprocess.check_output(["git", "rev-parse", "--git-common-dir"], cwd=ROOT, text=True)
        media = ROOT / metadata.strip() / "lfs" / "objects"
    mismatches = []
    all_slugs = set()
    runtime_groups = {}
    for category, (first, count, directory) in CATEGORIES.items():
        catalog = EXPORTS / category / "catalog.json"
        entries = json.loads(archived_file(catalog) if media else catalog.read_bytes())["models"]
        assert len(entries) == count
        runtime_groups[directory] = [entry["slug"] for entry in entries]
        for number, model in enumerate(entries, first):
            slug = model["slug"]
            assert model.get("gdd_facility_id", number) == number
            assert rules[number - 1]["id"] == number - 1
            assert slug not in all_slugs and slug in definitions
            all_slugs.add(slug)
            glb = ROOT / model["glb"]
            lfbm = ROOT / model["lfbm"]
            assert glb == EXPORTS / category / f"{slug}.glb"
            assert lfbm == ROOT / "SimpleGame" / "Assets" / "Models" / directory / f"{slug}.lfbm"
            mesh_nodes, triangles = glb_geometry(archived_mesh(glb, media) if media else glb)
            if (mesh_nodes, triangles) != (model["part_count"], model["triangle_count"]):
                mismatches.append(f"{slug}: catalog {model['part_count']} parts/{model['triangle_count']} tris, "
                                  f"GLB {mesh_nodes} mesh nodes/{triangles} tris")
            expected = model["part_count"], 3 * model["triangle_count"]
            if media and slug == "detached_residence":
                # The archive contains two successive deliveries. Match each
                # to its own source, including all runtime vertex bytes.
                before = archived_mesh(ROOT / "artifacts/tripo-deployment/backup/detached_residence-before.lfbm", media)
                with before.open("rb") as original:
                    magic, version, nodes, points = struct.unpack("<4sIII", original.read(16))
                    assert magic == b"LFBM" and version == 2 and (nodes, points) == expected, before
                deployed = archived_mesh(ROOT / "artifacts/tripo-runtime-candidate/detached_residence-interior.lfbm", media)
                if not filecmp.cmp(deployed, lfbm, shallow=False):
                    mismatches.append(f"{slug}: bytes differ from deployed interior asset {deployed.name}")
                with deployed.open("rb") as interior:
                    magic, version, nodes, points = struct.unpack("<4sIII", interior.read(16))
                    assert magic == b"LFBM" and version == 2 and nodes > 0 and points % 3 == 0, deployed
                    expected = nodes, points
                print(f"{slug}: catalog and pre-deployment match, checking interior revision ({nodes} parts, {points//3} tris)")
            with lfbm.open("rb") as source:
                magic, version, parts, vertices = struct.unpack("<4sIII", source.read(16))
                assert magic == b"LFBM" and version == model.get("lfbm_version", 1) and version in (1, 2), lfbm
                if version == 2:
                    materials, = struct.unpack("<I", source.read(4))
                    assert 1 <= materials <= 256, lfbm
                    expected_size = 20 + 112 * materials + 88 * parts + 52 * vertices
                else:
                    expected_size = 16 + 84 * parts + 40 * vertices
                if (parts, vertices) != expected:
                    mismatches.append(f"{slug}: expected {expected[0]} parts/{expected[1]//3} tris, "
                                      f"runtime {parts} parts/{vertices // 3} tris")
                assert lfbm.stat().st_size == expected_size, lfbm
    order = ("Living", "Industrial", "PublicSafety", "Research", "Infrastructure")
    assert definitions == [slug for directory in order for slug in runtime_groups[directory]]
    if mismatches:
        raise ValueError("Export/runtime geometry differs:\n" + "\n".join(mismatches))
    print("PASS: 40 building types verified against source catalogs and deployed runtime geometry")

if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser()
    parser.add_argument("--runtime-only", action="store_true", help="Check installed LFBM files without comparing source exports")
    args = parser.parse_args()
    if args.runtime_only:
        audit_runtime()
    else:
        main()
