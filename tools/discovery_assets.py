#!/usr/bin/env python3
"""Export the v7 atlas frames losslessly or embed the versioned playback data."""

import argparse
import hashlib
from io import BytesIO
import json
from pathlib import Path
import struct
from zipfile import ZipFile
import zlib

ROOT = Path(__file__).resolve().parents[1]
ART = ROOT / "components/app_telescope/art"
OUTPUT = ART / "v7"
PREFIX = "Mosaico-Observatory-v7/"
SUBJECTS = (
    "asteroid",
    "santa",
    "cat_box",
    "astronaut_fishing",
    "asteroid_cratered",
    "asteroid_shard",
    "asteroid_slab",
    "asteroid_cracked",
    "asteroid_binary",
    "asteroid_cluster",
    "snail_asteroid",
    "moon_cookie",
)


def export_subject(archive, subject):
    from PIL import Image

    known = {}
    records = []
    payload = bytearray()
    previous = None
    for page in subject["atlases"]:
        source = archive.read(PREFIX + page["file"])
        if hashlib.sha256(source).hexdigest() != page["sha256"]:
            raise ValueError(page["file"])
        with Image.open(BytesIO(source)) as atlas:
            if atlas.mode != "RGBA" or atlas.size != (1024, 1024):
                raise ValueError(page["file"])
            for slot in range(page["valid_frames"]):
                x, y = slot % 8 * 128, slot // 8 * 128
                frame = atlas.crop((x, y, x + 128, y + 128)).tobytes()
                if frame not in known:
                    key = len(known)
                    packed = zlib.compress(frame, 9)
                    delta = False
                    if key % 16 and len(records) not in (42, 160, 172):
                        diff = bytes((a - b) & 255 for a, b in zip(frame, previous))
                        candidate = zlib.compress(diff, 6)
                        if len(candidate) < len(packed):
                            packed, delta = candidate, True
                    known[frame] = key
                    previous = frame
                    payload.extend(struct.pack("<HH", len(packed), delta))
                    payload.extend(packed)
                records.append(known[frame])
    if len(records) != subject["frame_count"] or len(known) > 255:
        raise ValueError(subject["id"])
    return bytes(records) + payload


def convert(package):
    OUTPUT.mkdir(parents=True, exist_ok=True)
    with ZipFile(package) as archive:
        manifest = json.loads(archive.read(PREFIX + "assets/manifest.json"))
        subjects = {a["id"]: a for a in manifest["assets"]}
        if set(subjects) != set(SUBJECTS) or manifest["fps"] != 24:
            raise ValueError("Expected the approved 12-group v7 package")
        for name in SUBJECTS:
            subject = subjects[name]
            data = export_subject(archive, subject)
            (OUTPUT / f"{name}.bin").write_bytes(data)
        # The firmware uses just the frame counts and display geometry. Atlas
        # hashes and authoring paths are only needed while reading the ZIP.
        fields = ("id", "frame_count", "display")
        assets = [{field: item[field] for field in fields} for item in subjects.values()]
        (OUTPUT / "manifest.json").write_text(json.dumps({"assets": assets}, indent=2) + "\n")


def embed(output):
    manifest = json.loads((OUTPUT / "manifest.json").read_text())
    subjects = {a["id"]: a for a in manifest["assets"]}
    with output.open("w", encoding="utf-8") as stream:
        stream.write('#include "discovery_data.h"\n')
        album = (ART / "album.bin").read_bytes()
        stream.write("const uint8_t album_z[] = {\n")
        for offset in range(0, len(album), 64):
            stream.write(",".join(map(str, album[offset : offset + 64])) + ",\n")
        stream.write("};\nconst unsigned album_z_size = sizeof(album_z);\n")
        for name in SUBJECTS:
            data = (OUTPUT / f"{name}.bin").read_bytes()
            stream.write(f"static const uint8_t bytes_{name}[] = {{\n")
            for offset in range(0, len(data), 64):
                stream.write(",".join(map(str, data[offset : offset + 64])) + ",\n")
            stream.write("};\n")
        stream.write("const discovery_data_t discovery_data[APP_OBSERVATION_ENCOUNTER_COUNT] = {\n")
        for name in SUBJECTS:
            item = subjects[name]
            display = item["display"]
            width = display["full_canvas_px"]
            x, y = display["top_left_px"]
            frames = item["frame_count"]
            if frames != (208 if name == "santa" else 192) or not (176 <= x <= 344 - width and 188 <= y <= 352 - width):
                raise ValueError(f"Unexpected v7 geometry or timeline: {name}")
            digest = hashlib.sha256((OUTPUT / f"{name}.bin").read_bytes()).hexdigest()[:16]
            stream.write(
                f'[APP_OBSERVATION_ENCOUNTER_{name.upper()}] = {{ "{name}", "{digest}", bytes_{name}, '
                f"sizeof(bytes_{name}), {frames}, {width}, {x}, {y} }},\n"
            )
        stream.write("};\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("convert").add_argument("package", type=Path)
    commands.add_parser("embed").add_argument("output", type=Path)
    args = parser.parse_args()
    if args.command == "convert":
        convert(args.package)
    else:
        embed(args.output)
