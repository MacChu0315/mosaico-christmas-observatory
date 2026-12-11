#!/usr/bin/env python3
"""Emit C data from the three little-endian RGB565 opening cards."""

from pathlib import Path
from struct import iter_unpack
import sys


def main():
    output, *sources = map(Path, sys.argv[1:])
    pixel_count = 480 * 480
    cards = [source.read_bytes() for source in sources]
    if len(cards) != 3 or any(len(card) != pixel_count * 2 for card in cards):
        raise ValueError("Expected three 480 × 480 RGB565 cards")
    with output.open("w", encoding="utf-8") as stream:
        stream.write("#include <stdint.h>\n\n")
        stream.write(f"const uint16_t telescope_opening_cards[3][{pixel_count}] = {{\n")
        for card in cards:
            stream.write("    {\n")
            for offset in range(0, len(card), 64):
                values = ", ".join(f"0x{pixel:04x}" for (pixel,) in iter_unpack("<H", card[offset : offset + 64]))
                stream.write(f"        {values},\n")
            stream.write("    },\n")
        stream.write("};\n")


if __name__ == "__main__":
    main()
