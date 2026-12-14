#!/usr/bin/env python3
"""Render the static RGB565 album layers from the original v7 sprite sheets."""

import argparse
from io import BytesIO
import json
from pathlib import Path
import struct
from zipfile import ZipFile
import zlib

from PIL import Image, ImageDraw, ImageFilter, ImageFont
from discovery_assets import ART, PREFIX, SUBJECTS

# Explicit pose per entry. Labels stay hidden until the full reveal.
ENTRIES = (
    ("asteroid", 0, "Asteroid"),
    ("asteroid_cratered", 0, "Crater Rock"),
    ("asteroid_shard", 0, "Shard"),
    ("asteroid_slab", 0, "Slab"),
    ("asteroid_cracked", 0, "Split Rock"),
    ("asteroid_binary", 0, "Twins"),
    ("asteroid_cluster", 0, "Cluster"),
    ("santa", 116, "Santa"),
    ("cat_box", 96, "Box Cat"),
    ("astronaut_fishing", 64, "Star Fisher"),
    ("snail_asteroid", 144, "Space Snail"),
    ("moon_cookie", 82, "Moon Cookie"),
)
SCALE = 3
GOLD = "#f4c888"
INK = "#0a1421"
CREAM = "#fff1d3"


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


def render(package, fonts):
    def font(name, size):
        return ImageFont.truetype(str(fonts / f"Noto{name}CJK-Bold.ttc"), size * SCALE, index=2)

    title, label, hint = font("Serif", 29), font("Sans", 14), font("Sans", 15)
    for _, _, name in ENTRIES:
        if not name.isascii() or label.getlength(name) > 90 * SCALE:
            raise ValueError(f"Expected a short English album label: {name}")
    base = Image.new("RGB", point(480, 480), INK)
    draw = ImageDraw.Draw(base)
    draw.ellipse(box(34, 26, 26, 26), outline="#ab8c62", width=3)
    star(draw, 47, 39, 17, GOLD)
    star(draw, 60, 24, 4, CREAM)
    draw.text(point(76, 38), "Discoveries", font=title, fill=CREAM, anchor="lm")
    draw.line([point(28, 72), point(452, 72)], fill="#37485b", width=3)
    draw.line([point(28, 72), point(62, 72)], fill=GOLD, width=4)
    draw.text(point(240, 449), "Press AI to return", font=hint, fill="#a6b7cb", anchor="mm")
    for x in (158, 322):
        star(draw, x, 450, 4, GOLD)

    def compose(image, index, sprite, seen):
        draw = ImageDraw.Draw(image)
        x, y = 24 + index % 4 * 110, 86 + index // 4 * 114
        draw.rounded_rectangle(
            box(x, y, 101, 105),
            radius=12 * SCALE,
            fill="#1d2b39" if seen else "#122030",
            outline="#806d53" if seen else "#26384a",
            width=SCALE,
        )
        if seen:
            star(draw, x + 90, y + 11, 4, GOLD)
            draw.text(point(x + 51, y + 88), ENTRIES[index][2], font=label, fill=CREAM, anchor="mm")
        pad = point(x + 51, y + (40 if seen else 53))
        origin = (pad[0] - sprite.width // 2, pad[1] - sprite.height // 2)
        mask = sprite.getchannel("A")
        if seen:
            image.paste(sprite, origin, mask)
        else:
            image.paste("#586c81", origin, mask.filter(ImageFilter.MaxFilter(7)))
            image.paste("#314257", origin, mask)

    assert set(SUBJECTS) == {name for name, _, _ in ENTRIES}
    color = base.copy()
    with ZipFile(package) as archive:
        assets = json.loads(archive.read(PREFIX + "assets/manifest.json"))["assets"]
        for i, (name, frame, _) in enumerate(ENTRIES):
            asset = next(a for a in assets if a["id"] == name)
            page = asset["atlases"][frame // 64]
            with Image.open(BytesIO(archive.read(PREFIX + page["file"]))) as atlas:
                x, y = frame % 8 * 128, frame % 64 // 8 * 128
                sprite = atlas.crop((x, y, x + 128, y + 128))
                sprite = sprite.crop(sprite.getchannel("A").getbbox())
                scale = min(68 / sprite.width, 57 / sprite.height)
                sprite = sprite.resize(point(sprite.width * scale, sprite.height * scale), Image.Resampling.LANCZOS)
                for image, seen in [(color, True), (base, False)]:
                    compose(image, i, sprite, seen)
    base = base.resize((480, 480), Image.Resampling.LANCZOS)
    color = color.resize((480, 480), Image.Resampling.LANCZOS)
    data = rgb565(base)
    for i in range(len(ENTRIES)):
        x, y = 21 + i % 4 * 110, 83 + i // 4 * 114
        data.extend(rgb565(color.crop((x, y, x + 108, y + 112))))
    for count in range(len(ENTRIES) + 1):
        progress = Image.new("RGB", point(120, 40), INK)
        draw = ImageDraw.Draw(progress)
        draw.text(point(2, 19), "Found", font=hint, fill="#a6b7cb", anchor="lm")
        draw.text(point(116, 19), f"{count} / 12", font=font("Sans", 19), fill=GOLD, anchor="rm")
        data.extend(rgb565(progress.resize((120, 40), Image.Resampling.LANCZOS)))
    return zlib.compress(data, 9)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    parser.add_argument("--fonts", type=Path, default=Path("/usr/share/fonts/opentype/noto"))
    args = parser.parse_args()
    (ART / "album.bin").write_bytes(render(args.package, args.fonts))
