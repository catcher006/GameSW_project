from pathlib import Path
import json
import re
import struct

ROOT = Path(__file__).resolve().parents[1]
EXPORTS = ROOT / "art" / "exports"
CATEGORIES = {
    "living-facilities": (1, 14, "Living"),
    "public-safety-facilities": (15, 6, "PublicSafety"),
    "industrial-facilities": (21, 11, "Industrial"),
    "research-facilities": (32, 4, "Research"),
    "infrastructure-communications": (36, 5, "Infrastructure"),
}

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


def main():
    model_header = (ROOT / "SimpleGame" / "ModularBuildingModel.h").read_text(encoding="utf-8")
    definitions = re.findall(r'^        \{"([a-z_]+)",.*\},?$', model_header, re.M)
    rules = json.loads((ROOT / "data" / "facility-balance.json").read_text(encoding="utf-8"))["facilities"]
    assert len(rules) == len(definitions) == 40
    mismatches = []
    all_slugs = set()
    runtime_groups = {}
    for category, (first, count, directory) in CATEGORIES.items():
        entries = json.loads((EXPORTS / category / "catalog.json").read_text(encoding="utf-8"))["models"]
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
            mesh_nodes, triangles = glb_geometry(glb)
            if (mesh_nodes, triangles) != (model["part_count"], model["triangle_count"]):
                mismatches.append(f"{slug}: catalog {model['part_count']} parts/{model['triangle_count']} tris, "
                                  f"GLB {mesh_nodes} mesh nodes/{triangles} tris")
            with lfbm.open("rb") as source:
                magic, version, parts, vertices = struct.unpack("<4sIII", source.read(16))
                assert magic == b"LFBM" and version == model.get("lfbm_version", 1) and version in (1, 2), lfbm
                if version == 2:
                    materials, = struct.unpack("<I", source.read(4))
                    assert 1 <= materials <= 256, lfbm
                    expected_size = 20 + 112 * materials + 88 * parts + 52 * vertices
                else:
                    expected_size = 16 + 84 * parts + 40 * vertices
                if (parts, vertices) != (model["part_count"], 3 * model["triangle_count"]):
                    mismatches.append(f"{slug}: catalog {model['part_count']} parts/{model['triangle_count']} tris, "
                                      f"runtime {parts} parts/{vertices // 3} tris")
                assert lfbm.stat().st_size == expected_size, lfbm
    order = ("Living", "Industrial", "PublicSafety", "Research", "Infrastructure")
    assert definitions == [slug for directory in order for slug in runtime_groups[directory]]
    if mismatches:
        raise ValueError("Export/runtime geometry differs:\n" + "\n".join(mismatches))
    print("PASS: 40 canonical building types with matching Blender GLB and runtime LFBM assets")

if __name__ == "__main__":
    main()
