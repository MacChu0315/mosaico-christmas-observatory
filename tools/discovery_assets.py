#!/usr/bin/env python3
"""Convert the approved atlases and embed their ordered RGBA frames."""

from pathlib import Path
import argparse

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "assets/source/discoveries_b_v2"
RUNTIME = ROOT / "components/app_telescope/art/discoveries"
FRAME_SIZE = 128
FRAME_BYTES = FRAME_SIZE * FRAME_SIZE * 4
ATLASES = {
    "asteroid": (3, 2),
    "santa": (4, 2),
    "cat_box": (4, 2),
    "astronaut_fishing": (3, 2),
}


def convert():
    from PIL import Image

    RUNTIME.mkdir(parents=True, exist_ok=True)
    for name, (columns, rows) in ATLASES.items():
        with Image.open(SOURCE / f"{name}.png") as atlas:
            if atlas.mode != "RGBA" or atlas.size != (columns * FRAME_SIZE, rows * FRAME_SIZE):
                raise ValueError(f"Invalid atlas dimensions or pixel format: {name}")
            frames = []
            for row in range(rows):
                for col in range(columns):
                    x, y = col * FRAME_SIZE, row * FRAME_SIZE
                    frames.append(atlas.crop((x, y, x + FRAME_SIZE, y + FRAME_SIZE)).tobytes())
        (RUNTIME / f"{name}.rgba.bin").write_bytes(b"".join(frames))


def embed(output):
    with output.open("w", encoding="utf-8") as stream:
        stream.write("// Generated from the ordered discovery frames.\n#include <stdint.h>\n")
        for name, (columns, rows) in ATLASES.items():
            data = (RUNTIME / f"{name}.rgba.bin").read_bytes()
            if len(data) != FRAME_BYTES * columns * rows:
                raise ValueError(f"Incorrect RGBA frame size or count: {name}")
            stream.write(f"\nconst uint8_t telescope_discovery_{name}[{len(data)}] = {{\n")
            for offset in range(0, len(data), 64):
                values = ", ".join(str(value) for value in data[offset : offset + 64])
                stream.write(f"    {values},\n")
            stream.write("};\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("convert", help="Export RGBA frames from the approved PNG atlases")
    commands.add_parser("embed", help="Generate the C build input").add_argument("output", type=Path)
    args = parser.parse_args()
    if args.command == "convert":
        convert()
    else:
        embed(args.output)


if __name__ == "__main__":
    main()
