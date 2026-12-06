"""Bake OpenGL element arrays for a review package from the existing LFBM v2 and rig files."""

import argparse
import hashlib
import json
from pathlib import Path
import struct
from tempfile import TemporaryDirectory

import numpy as np


COLLISION_ONLY = 512
INTERIOR_ONLY = 2048
PART = struct.Struct("<64siIIIII")


def read_model(path):
    data = path.read_bytes()
    magic, version, part_count, corner_count, material_count = struct.unpack_from("<4s4I", data)
    if (magic, version) != (b"LFBM", 2) or not 0 < material_count <= 256:
        raise ValueError(f"Expected an LFBM v2 model with a material table in {path}")
    offset = 20 + material_count * 112
    vertex_offset = offset + part_count * PART.size
    if len(data) != vertex_offset + corner_count * 52:
        raise ValueError(f"Invalid LFBM length in {path}")
    parts = list(PART.iter_unpack(data[offset:vertex_offset]))
    next_corner = 0
    for name, floor, flags, side, first, count, material in parts:
        if first != next_corner or count % 3 or material >= material_count:
            raise ValueError(f"Invalid part {name!r} in {path}")
        next_corner += count
    if next_corner != corner_count:
        raise ValueError(f"Incomplete part table in {path}")
    vertices = np.frombuffer(data, "<f4", offset=vertex_offset).reshape(-1, 13)
    if not np.isfinite(vertices).all():
        raise ValueError(f"Nonfinite model vertex in {path}")
    # A byte-identical direct stream can bypass runtime deduplication. Apply the
    # canonical loader's vertex checks before signing anything for that path.
    normal_squared = np.sum(vertices[:, 3:6] ** 2, axis=1)
    if (np.any(np.abs(vertices[:, :2]) > 1000) or np.any(vertices[:, 2] < -.05)
            or np.any(vertices[:, 2] > 1000) or np.any(vertices[:, 6:10] < 0)
            or np.any(vertices[:, 6:10] > 1) or np.any(np.abs(vertices[:, 10:12]) > 1e6)
            or np.any(vertices[:, 12] < 0) or np.any(vertices[:, 12] > 1)
            or np.any(normal_squared < .8) or np.any(normal_squared > 1.2)):
        raise ValueError(f"Invalid coordinates, normal, color, UV or AO in {path}")
    return parts, vertices, hashlib.sha256(data).digest()


def record_keys(vertices):
    vertices = np.ascontiguousarray(vertices)
    return vertices.view(np.dtype((np.void, vertices.dtype.itemsize * vertices.shape[1]))).ravel()


def first_indices(source, target):
    # Address the first matching source record, preserving signed zero and all attribute bits.
    keys, first = np.unique(record_keys(source), return_index=True)
    target_keys = record_keys(target)
    match = np.searchsorted(keys, target_keys)
    if np.any(match == len(keys)) or not np.array_equal(keys[match], target_keys):
        raise ValueError("A candidate vertex cannot be represented by its source part")
    return first[match]


def shadow_parts(path, receipt, part_count):
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != receipt["sha256"]:
        raise ValueError(f"Shadow mesh differs from the review receipt for {path}")
    magic, count, vertex_count, element_count = struct.unpack_from("<4s3I", data)
    if magic != b"ESP1" or count != part_count or element_count != 3 * receipt["triangles"]:
        raise ValueError(f"Invalid shadow mesh header in {path}")
    counts = np.frombuffer(data, "<u4", count, 16)
    offset = 16 + count * 4
    if len(data) != offset + vertex_count * 20 + element_count * 4 or counts.sum() != element_count:
        raise ValueError(f"Invalid shadow mesh length in {path}")
    vertices = np.frombuffer(data, "<f4", vertex_count * 5, offset).reshape(-1, 5)
    indices = np.frombuffer(data, "<u4", element_count, offset + vertex_count * 20)
    start = 0
    result = []
    for part, length in enumerate(counts.tolist()):
        corners = indices[start:start + length]
        if length % 3 or np.any(corners >= vertex_count) or np.any(vertices[corners, 4].view("<u4") != part):
            raise ValueError(f"Invalid shadow part {part} in {path}")
        result.append(vertices[corners, :4])
        start += length
    return result


def model_elements(original, targets, part_layout, direct, shadow):
    source_parts, source, _ = original
    result = []
    base = 0
    for s, target, unique_count in zip(source_parts, targets, part_layout):
        if not unique_count:
            continue
        start, count = s[4:6]
        source_part = source[start:start + count]
        if len(target):
            if shadow:
                # Only position and alpha are read by the existing shadow passes.
                columns = [0, 1, 2, 9]
                corners = first_indices(source_part[:, columns], target)
            else:
                corners = first_indices(source_part, target)
            if not direct:
                _, first, inverse = np.unique(record_keys(source_part), return_index=True, return_inverse=True)
                # The runtime hash table numbers distinct records in first-occurrence order.
                corners = first.argsort().argsort()[inverse.ravel()[corners]]
            result.append(((base + corners).astype("<u4"), not bool(s[2] & INTERIOR_ONLY)))
        base += count if direct else unique_count
    return result


def pack_ranges(parts):
    # GL 3.3 applies one base vertex per draw. Keep 32-bit elements if even one triangle needs them.
    wide = any(np.any(np.ptp(indices.reshape(-1, 3), axis=1) > 65535) for indices, _ in parts)
    width = 4 if wide else 2
    runs = []
    payload = bytearray()
    pending = []
    lower = upper = 0
    exterior = None

    def flush():
        if pending:
            base = 0 if wide else lower
            elements = np.concatenate(pending)
            runs.append((len(payload) // width, len(elements), base, int(exterior)))
            payload.extend((elements - base).astype("<u4" if wide else "<u2").tobytes())
            pending.clear()

    for elements, outside in parts:
        blocks = [elements]
        while blocks:
            block = blocks.pop()
            low, high = int(block.min()), int(block.max())
            if not wide and high - low > 65535:
                middle = len(block) // 6 * 3
                blocks.extend([block[middle:], block[:middle]])
                continue
            if pending and (outside != exterior or not wide and max(high, upper) - min(low, lower) > 65535):
                flush()
            lower = min(lower, low) if pending else low
            upper = max(upper, high) if pending else high
            exterior = outside
            pending.append(block)
    flush()
    return payload, width, runs


def rig_geometry(path):
    data = path.read_bytes()
    magic, vertices, indices, bones, samples, texture_side = struct.unpack_from("<4s5I", data)
    end = 24 + vertices * 52
    expected_bytes = end + indices * 4 + 3 * samples * bones * 16 * 4 + texture_side ** 2 * 3
    if (magic != b"PRG1" or not 0 < bones <= 128 or not 2 <= samples <= 120
            or not 4 <= texture_side <= 2048 or not 0 < vertices <= 500000
            or not 0 < indices <= 1500000 or indices % 3 or len(data) != expected_bytes):
        raise ValueError(f"Invalid rig geometry in {path}")
    records = np.frombuffer(data, np.uint8, vertices * 52, 24).reshape(-1, 52)
    elements = np.frombuffer(data, "<u4", indices, end)
    if elements.max() >= vertices:
        raise ValueError(f"Rig index exceeds its vertex count in {path}")
    animation = data[end + indices * 4:]
    return records, elements, (bones, samples, texture_side, hashlib.sha256(animation).digest())


def bake(assets, trials, output):
    payloads = {}
    resources, declarations, sets, direct_models = [], [], [], []
    def initializer(values):
        return "{" + ",".join(map(str, values)) + "}"

    def emit(model_id, kind, parts, digest):
        payload, width, runs = pack_ranges(parts)
        name = f"f{model_id}_{kind}"
        payloads[name + ".bin"] = payload
        resource_id = 3100 + len(resources)
        resources.append(f'{resource_id} RCDATA "{name}.bin"')
        declarations.append(f"static const FRun {name}_runs[]=" + initializer(map(initializer, runs)) + ";")
        sets.append(initializer([model_id, kind, resource_id, width, len(payload) // width, len(runs),
                                 name + "_runs", initializer(digest), initializer(hashlib.sha256(payload).digest())]))

    review = trials / "review-assets"
    body_files = {}
    for line in (review / "body.lst").read_text(encoding="utf-8-sig").splitlines():
        if not line.strip():
            continue
        number, filename = line.split(maxsplit=1)
        model_id = int(number)
        if model_id in body_files:
            raise ValueError(f"Duplicate body selection for model {model_id}")
        body_files[model_id] = Path(filename).name
    seen_ids = set()
    for entry in json.loads((trials / "shadow-packs.json").read_text(encoding="utf-8-sig")):
        model_id, filename = entry["id"], entry["name"] + ".lfbm"
        if not 0 <= model_id < 42 or model_id in seen_ids:
            raise ValueError(f"Invalid or duplicate model id {model_id}")
        seen_ids.add(model_id)
        source_path, = assets.rglob(filename)
        original = read_model(source_path)
        parts, vertices, digest = original
        layout = [0 if p[2] & COLLISION_ONLY or not p[5] else
                  len(np.unique(record_keys(vertices[p[4]:p[4] + p[5]]))) for p in parts]
        corners = sum(p[5] for p, count in zip(parts, layout) if count)
        direct = corners * 56 <= sum(layout) * 56 + corners * 4
        if direct:
            direct_models.append(model_id)
        body = review / filename
        if model_id in body_files:
            if body_files.pop(model_id) != filename:
                raise ValueError(f"Body selection differs from the model catalog for {model_id}")
            candidate_parts, candidate_vertices, _ = read_model(body)
            if len(candidate_parts) != len(parts) or any(s[:4] != t[:4] or s[6] != t[6]
                                                         for s, t in zip(parts, candidate_parts)):
                raise ValueError(f"Candidate part identity or material changed for {body}")
            targets = [candidate_vertices[t[4]:t[4] + t[5]] for t in candidate_parts]
            emit(model_id, 0, model_elements(original, targets, layout, direct, False), digest)
        shadow = review / f"{model_id}.esp"
        targets = shadow_parts(shadow, entry["candidate"], len(parts))
        emit(model_id, 1, model_elements(original, targets, layout, direct, True), digest)

    if body_files:
        raise ValueError(f"Body selections missing from the shadow catalog: {sorted(body_files)}")
    rig, = assets.rglob("player_male.rig")
    source, source_indices, skeleton = rig_geometry(rig)
    light, light_indices, candidate_skeleton = rig_geometry(review / "player-safe.rig")
    if candidate_skeleton != skeleton:
        raise ValueError("The shared player rig requires identical bones, animation samples and atlas")
    elements = first_indices(source, light)[light_indices].astype("<u4")
    digest = hashlib.sha256(source.tobytes() + source_indices.tobytes()).digest()
    emit(42, 2, [(elements, True)], digest)
    declarations.append("static const FSet fSets[]={" + ",\n".join(sets) + "};")
    declarations.append("static const int fDirectModels[]=" + initializer(direct_models + [-1]) + ";")
    payloads["indices.rc"] = ("\r\n".join(resources) + "\r\n").encode("ascii")
    payloads["indices.inc"] = ("\n".join(declarations) + "\n").replace("\n", "\r\n").encode("ascii")
    # Finish reading and checking every input before replacing a previous build.
    output.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=output) as directory:
        staging = Path(directory)
        for name, data in payloads.items():
            (staging / name).write_bytes(data)
        published = []
        try:
            for name in payloads:
                destination = output / name
                backup = staging / (name + ".old")
                if destination.exists():
                    backup.write_bytes(destination.read_bytes())
                (staging / name).replace(destination)
                published.append(name)
        except OSError:
            for name in reversed(published):
                backup = staging / (name + ".old")
                if backup.exists():
                    backup.replace(output / name)
                else:
                    (output / name).unlink()
            raise


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("assets", type=Path)
    parser.add_argument("trials", type=Path, help="Existing 09-E derivative directory")
    parser.add_argument("output", type=Path, help="Review build intermediate directory")
    args = parser.parse_args()
    bake(args.assets, args.trials, args.output)
