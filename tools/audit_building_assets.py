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
            with glb.open("rb") as source:
                magic, version, size = struct.unpack("<4sII", source.read(12))
                assert (magic, version, size) == (b"glTF", 2, glb.stat().st_size), glb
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
