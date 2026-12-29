#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Packs the generator's pebble PNGs into R5 Setup's .ico, unchanged.

An .ico may hold PNG images as they are (Windows Vista and later), so
every size in the icon is a file scripts/generate-r5-artwork.py wrote,
byte for byte: nothing is scaled or redrawn ("The pebble", AGENTS.md).

    make_icon.py <out.ico> <png> [<png> ...]
"""

import struct
import sys


def png_size(data, name):
    if data[:8] != b"\x89PNG\r\n\x1a\n" or data[12:16] != b"IHDR":
        sys.exit(f"{name}: not a PNG")
    return struct.unpack(">II", data[16:24])


def main(argv):
    if len(argv) < 3:
        sys.exit(__doc__)
    images = []
    for name in argv[2:]:
        with open(name, "rb") as source:
            data = source.read()
        width, height = png_size(data, name)
        if width != height or width > 256:
            sys.exit(f"{name}: {width}x{height}, an icon needs a square of "
                     "at most 256")
        images.append((width, data))
    images.sort(key=lambda image: image[0])

    header = struct.pack("<HHH", 0, 1, len(images))
    offset = 6 + 16 * len(images)
    entries = b""
    for width, data in images:
        size = width % 256  # 256 is written as 0
        entries += struct.pack("<BBBBHHII", size, size, 0, 0, 1, 32,
                               len(data), offset)
        offset += len(data)
    with open(argv[1], "wb") as target:
        target.write(header + entries + b"".join(d for _, d in images))


if __name__ == "__main__":
    main(sys.argv)
