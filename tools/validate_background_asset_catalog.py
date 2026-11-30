"""Validate the production contract; planned assets do not count as delivered art."""
import argparse
import json
import math
from pathlib import Path
import re
import struct
import sys
import zlib

PROJECT = Path(__file__).resolve().parents[1]
STAGES = ["Ruined", "Stabilized", "Restored", "Advanced"]
MAPS = {
    "basecolor": ("basecolor.png", "sRGB", "RGB", 8),
    "normal": ("normal.png", "linear", "RGB", 8),
    "roughness": ("roughness.png", "linear", "R", 8),
}


def require(value, message):
    if not value:
        raise ValueError(message)


def integer(value):
    return type(value) is int


def positive(value):
    return type(value) in (int, float) and math.isfinite(value) and value > 0


def local_path(value):
    require(isinstance(value, str) and value and "\\" not in value,
            "Asset paths must use project-relative forward slashes")
    require(not Path(value).is_absolute() and ":" not in value and ".." not in Path(value).parts,
            "Asset path must stay inside the project")
    path = (PROJECT / value).resolve()
    require(path.is_relative_to(PROJECT), "Asset path resolves outside the project")
    return path


def png_header(path, map_name, expected_size):
    # Metadata check only; visual quality, opacity and vector alignment need image/GPU review.
    with path.open("rb") as stream:
        header = stream.read(33)
    require(len(header) == 33 and header[:8] == b"\x89PNG\r\n\x1a\n",
            f"{path}: invalid PNG signature/header")
    length = struct.unpack(">I", header[8:12])[0]
    require(length == 13 and header[12:16] == b"IHDR", f"{path}: missing IHDR")
    require(zlib.crc32(header[12:29]) == struct.unpack(">I", header[29:33])[0],
            f"{path}: corrupt IHDR")
    w, h, depth, color, compression, filtering, interlace = struct.unpack(">IIBBBBB", header[16:29])
    require((w, h) == (expected_size, expected_size), f"{path}: unexpected resolution {w}x{h}")
    require(depth == 8 and color in ((0, 2, 6) if map_name == "roughness" else (2, 6)),
            f"{path}: incompatible map bit depth/channels")
    require(compression == 0 and filtering == 0 and interlace in (0, 1), f"{path}: invalid PNG encoding")


def validate(catalog, check_ready=False):
    require(catalog.get("schema_version") == 1 and catalog.get("status") == "specification",
            "Unsupported catalog version/status")
    require(catalog.get("single_material_per_image") is True, "New files must contain exactly one material map")
    require(catalog.get("stages") == STAGES, "Stages differ from the game's restoration stages")
    enum = (PROJECT / "SimpleGame/AssetDevelopment.h").read_text(encoding="utf-8")
    found = re.search(r"enum class DevelopmentStage\s*\{([^}]+)\}", enum)
    require(found and [part.strip() for part in found[1].split(",")] == STAGES,
            "Game DevelopmentStage changed: update this contract explicitly")
    require(catalog.get("stage_slugs") == {stage: stage.lower() for stage in STAGES}, "Invalid stage paths")
    coordinates = catalog.get("coordinates", {})
    require(coordinates == {"units": "metres", "up": "+Z", "ground_u": "+X", "ground_v": "+Y",
                            "normal_green": "+V", "png_top_row": "V=1", "mirror_allowed_initially": False},
            "Invalid world/normal-map coordinate contract")
    require(catalog.get("map_contract") == {key: dict(zip(
        ("filename", "color_space", "channel", "bit_depth"), value)) for key, value in MAPS.items()},
        "Required map contract changed (normal and roughness must remain linear)")
    selection = catalog.get("selection", {})
    for rule in ("preserve_variant_across_stages", "preserve_repeat_across_stages",
                 "geometry_change_requires_space_update", "power_independent_of_stage", "weather_independent_of_stage"):
        require(selection.get(rule) is True, f"Missing restoration invariant: {rule}")
    root = catalog.get("material_root")
    local_path(root)
    require(root == "SimpleGame/Assets/Background/Materials", "Unexpected production material root")
    known = set()
    materials = {}
    for group in ("materials", "overlays", "structures", "vegetation"):
        require(isinstance(catalog.get(group), list) and catalog[group], f"Empty asset group: {group}")
        for item in catalog[group]:
            asset_id = item.get("id", "")
            require(re.fullmatch(r"[a-z][a-z0-9_]*", asset_id) and asset_id not in known,
                    f"Invalid or duplicate asset ID: {asset_id}")
            known.add(asset_id)
            require(isinstance(item.get("label_ko"), str) and item["label_ko"], f"Missing label: {asset_id}")
            if group == "materials":
                repeat = item.get("repeat_m", [])
                require(len(repeat) == 2 and all(positive(v) for v in repeat), f"Invalid metre scale: {asset_id}")
                master, runtime = item.get("master_px"), item.get("runtime_px")
                require(integer(master) and integer(runtime) and runtime <= master and
                        512 <= master <= 4096 and runtime in (256, 512, 1024, 2048),
                        f"Invalid source/runtime resolution: {asset_id}")
                require(integer(item.get("variants")) and item["variants"] > 1, f"Missing art diversity: {asset_id}")
                materials[asset_id] = item
            elif group == "overlays":
                size = item.get("size_m", [])
                require(len(size) == 2 and all(positive(v) for v in size) and size[0] <= size[1],
                        f"Invalid decal size range: {asset_id}")
                require(integer(item.get("variants")) and item["variants"] > 1, f"Missing decal diversity: {asset_id}")
            else:
                require(item.get("kind") in (("vegetation",) if group == "vegetation" else ("mesh", "modular_mesh")),
                        f"Invalid asset representation: {asset_id}")

    def key(entry):
        material, stage, variant = entry.get("material"), entry.get("stage"), entry.get("variant")
        require(material in materials and stage in STAGES and integer(variant) and
                1 <= variant <= materials[material]["variants"], f"Invalid material/stage/variant reference: {entry}")
        return material, stage, variant

    planned = set()
    for entry in catalog.get("first_batch", []):
        entry_key = key(entry)
        require(entry_key not in planned and entry.get("status") == "planned", "First batch must be unique planned requests")
        planned.add(entry_key)
    require(planned == {(m, s, 1) for m in ("smart_asphalt", "composite_paving") for s in ("Ruined", "Restored")},
            "Initial validation batch changed; update the production spec with it")
    delivered = set()
    for entry in catalog.get("deliveries", []):
        material, stage, variant = entry_key = key(entry)
        require(entry_key not in delivered and entry.get("status") == "ready", "Invalid/duplicate delivery status")
        delivered.add(entry_key)
        maps = entry.get("maps", {})
        require(set(maps) == set(MAPS), "A ready delivery needs all three aligned maps")
        expected_dir = f"{root}/{material}/{stage.lower()}/v{variant:02d}"
        for map_name, (filename, _, _, _) in MAPS.items():
            require(maps[map_name] == f"{expected_dir}/{filename}", "Map path differs from the production convention")
            path = local_path(maps[map_name])
            if check_ready:
                require(path.is_file(), f"Missing ready asset: {path}")
                png_header(path, map_name, materials[material]["master_px"])
    return {group: len(catalog[group]) for group in ("materials", "overlays", "structures", "vegetation")}, len(delivered)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("catalog", nargs="?", type=Path, default=PROJECT / "BACKGROUND_ASSET_CATALOG.json")
    parser.add_argument("--check-ready", action="store_true", help="Also inspect declared ready PNG headers")
    args = parser.parse_args()
    try:
        catalog = json.loads(args.catalog.read_text(encoding="utf-8"))
        counts, ready = validate(catalog, args.check_ready)
        print("PASS: catalog IDs, game stages, map color spaces, metre scale and production references")
        print(", ".join(f"{key}={value}" for key, value in counts.items()))
        print(f"Initial batch: 4 sets / 12 required maps. Ready deliveries: {ready}.")
        if ready == 0:
            print("Specification only: no new artwork delivered or integrated.")
        if args.check_ready:
            print("PNG metadata checks only; pixel quality and GPU lighting require separate review.")
        return 0
    except (ValueError, TypeError, KeyError, OSError) as error:
        print(f"FAIL: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
