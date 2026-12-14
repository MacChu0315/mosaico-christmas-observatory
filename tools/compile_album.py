#!/usr/bin/env python3
"""Render the static RGB565 album layers from the original v7 sprite sheets."""

import argparse
from io import BytesIO
import json
from pathlib import Path
import struct
from zipfile import ZipFile
import zlib

from PIL import Image, ImageDraw, ImageFilter
from discovery_assets import ART, PREFIX, SUBJECTS

# Explicit pose per entry.
ENTRIES = (
    ("asteroid", 0),
    ("asteroid_cratered", 0),
    ("asteroid_shard", 0),
    ("asteroid_slab", 0),
    ("asteroid_cracked", 0),
    ("asteroid_binary", 0),
    ("asteroid_cluster", 0),
    ("santa", 116),
    ("cat_box", 96),
    ("astronaut_fishing", 64),
    ("snail_asteroid", 144),
    ("moon_cookie", 82),
)
SCALE = 3
GOLD = "#f4c888"
INK = "#0a1421"
CELL_W, CELL_H = 112, 144


def point(x, y):
    return (round(x * SCALE), round(y * SCALE))


def box(x, y, w, h):
    return (*point(x, y), *point(x + w, y + h))


def star(draw, x, y, size, color):
    corners = [(0, -1), (0.24, -0.22), (0.9, 0), (0.24, 0.22), (0, 1), (-0.24, 0.22), (-0.9, 0), (-0.24, -0.22)]
    draw.polygon([point(x + dx * size, y + dy * size) for dx, dy in corners], fill=color)


def rgb565(image):
    data = bytearray()
    for r, g, b in image.getdata():
        data.extend(struct.pack("<H", ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)))
    return data


def cell(index):
    return 16 + index % 4 * CELL_W, 24 + index // 4 * CELL_H


def render(package):
    base = Image.new("RGB", point(480, 480), INK)

    def compose(image, index, sprite, seen):
        draw = ImageDraw.Draw(image)
        x, y = cell(index)
        draw.rounded_rectangle(
            box(x + 5, y + 6, CELL_W - 10, CELL_H - 12),
            radius=16 * SCALE,
            fill="#1d2b39" if seen else "#122030",
            outline="#806d53" if seen else "#26384a",
            width=SCALE,
        )
        if seen:
            star(draw, x + CELL_W - 20, y + 21, 6, GOLD)
        pad = point(x + CELL_W / 2, y + CELL_H / 2)
        origin = (pad[0] - sprite.width // 2, pad[1] - sprite.height // 2)
        mask = sprite.getchannel("A")
        if seen:
            image.paste(sprite, origin, mask)
        else:
            image.paste("#586c81", origin, mask.filter(ImageFilter.MaxFilter(7)))
            image.paste("#314257", origin, mask)

    assert set(SUBJECTS) == {name for name, _ in ENTRIES}
    color = base.copy()
    with ZipFile(package) as archive:
        assets = json.loads(archive.read(PREFIX + "assets/manifest.json"))["assets"]
        for i, (name, frame) in enumerate(ENTRIES):
            asset = next(a for a in assets if a["id"] == name)
            page = asset["atlases"][frame // 64]
            with Image.open(BytesIO(archive.read(PREFIX + page["file"]))) as atlas:
                x, y = frame % 8 * 128, frame % 64 // 8 * 128
                sprite = atlas.crop((x, y, x + 128, y + 128))
                sprite = sprite.crop(sprite.getchannel("A").getbbox())
                scale = min(84 / sprite.width, 88 / sprite.height)
                sprite = sprite.resize(point(sprite.width * scale, sprite.height * scale), Image.Resampling.LANCZOS)
                for image, seen in [(color, True), (base, False)]:
                    compose(image, i, sprite, seen)
    base = base.resize((480, 480), Image.Resampling.LANCZOS)
    color = color.resize((480, 480), Image.Resampling.LANCZOS)
    data = rgb565(base)
    for i in range(len(ENTRIES)):
        x, y = cell(i)
        data.extend(rgb565(color.crop((x, y, x + CELL_W, y + CELL_H))))
    return zlib.compress(data, 9)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    args = parser.parse_args()
    (ART / "album.bin").write_bytes(render(args.package))
