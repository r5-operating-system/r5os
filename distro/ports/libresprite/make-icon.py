#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""LibreSprite's own icon as a vector icon.

  make-icon.py <ase16.png> <out.rdef>

The icon is a drawing of 16 by 16 squares. Every color becomes one shape
with the outlines of its squares, so the icon stays sharp at every size and
is the same drawing. Reads only 8-bit RGBA without interlace, which is what
LibreSprite has.
"""

import struct
import sys
import zlib

SIDE = 16
SCALE = 4  # an HVIF icon is 64 wide


def read_png(path):
    data = open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise SystemExit(f"{path}: not a PNG file")
    at, packed = 8, b""
    while at < len(data):
        length, kind = struct.unpack(">I4s", data[at:at + 8])
        body = data[at + 8:at + 8 + length]
        if kind == b"IHDR" and struct.unpack(">IIBBBBB", body) \
                != (SIDE, SIDE, 8, 6, 0, 0, 0):
            raise SystemExit(f"{path}: not 16 by 16 in 8-bit RGBA")
        if kind == b"IDAT":
            packed += body
        at += length + 12
    raw = zlib.decompress(packed)
    stride = SIDE * 4
    rows, before = [], bytearray(stride)
    for y in range(SIDE):
        start = y * (stride + 1)
        kind, line = raw[start], bytearray(raw[start + 1:start + 1 + stride])
        for x in range(stride):
            a = line[x - 4] if x >= 4 else 0
            b = before[x]
            c = before[x - 4] if x >= 4 else 0
            if kind == 1:
                line[x] = (line[x] + a) & 255
            elif kind == 2:
                line[x] = (line[x] + b) & 255
            elif kind == 3:
                line[x] = (line[x] + (a + b) // 2) & 255
            elif kind == 4:
                p = a + b - c
                near = min((abs(p - a), 0, a), (abs(p - b), 1, b),
                    (abs(p - c), 2, c))
                line[x] = (line[x] + near[2]) & 255
        rows.append([tuple(line[i:i + 4]) for i in range(0, stride, 4)])
        before = line
    return rows


def outlines(cells):
    """The outlines of a set of squares, the inside always on the right."""
    edges = {}
    for x, y in cells:
        for inside, start, end in (
                ((x, y - 1), (x, y), (x + 1, y)),
                ((x + 1, y), (x + 1, y), (x + 1, y + 1)),
                ((x, y + 1), (x + 1, y + 1), (x, y + 1)),
                ((x - 1, y), (x, y + 1), (x, y))):
            if inside not in cells:
                edges.setdefault(start, []).append(end)
    paths = []
    while edges:
        start = min(edges)
        path, at = [], start
        while True:
            to = edges[at].pop()
            if not edges[at]:
                del edges[at]
            path.append(at)
            at = to
            if at == start:
                break
        # only the corners
        paths.append([p for i, p in enumerate(path)
            if not (path[i - 1][0] == p[0] == path[(i + 1) % len(path)][0]
                or path[i - 1][1] == p[1] == path[(i + 1) % len(path)][1])])
    return paths


def main():
    rows = read_png(sys.argv[1])
    colors = {}
    for y, row in enumerate(rows):
        for x, color in enumerate(row):
            if color[3] != 0:
                colors.setdefault(color, set()).add((x, y))
    order = sorted(colors, key=lambda c: (c[3], len(colors[c])))
    styles, paths, shapes = b"", [], b""
    for index, color in enumerate(order):
        styles += bytes((1,) + color)
        # What is drawn over it is filled in too, so that no line of the
        # background shows between two shapes.
        cells = set(colors[color])
        if color[3] == 255:
            cells = cells.union(*(colors[c] for c in order[index:]))
        found = outlines(cells)
        shapes += bytes((10, index, len(found)))
        shapes += bytes(range(len(paths), len(paths) + len(found))) + b"\0"
        paths += found
    if len(paths) > 255 or any(len(path) > 255 for path in paths):
        raise SystemExit("too many outlines for a vector icon")
    icon = b"ncif" + bytes((len(order),)) + styles + bytes((len(paths),))
    for path in paths:
        # 2: closed, 8: only straight lines; a coordinate is its value + 32
        icon += bytes((2 | 8, len(path)))
        icon += bytes(v * SCALE + 32 for point in path for v in point)
    icon += bytes((len(order),)) + shapes
    text = icon.hex().upper()
    with open(sys.argv[2], "w", encoding="utf-8", newline="\n") as out:
        out.write("resource vector_icon array {\n")
        for i in range(0, len(text), 64):
            out.write(f'\t$"{text[i:i + 64]}"\n')
        out.write("};\n")


if __name__ == "__main__":
    main()
