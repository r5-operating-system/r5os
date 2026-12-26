#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""The picture for scripts/scaling-wallpaper-guest.sh, and the check of what
the second screen showed.
  scaling-wallpaper-check.py pattern FILE.png [WIDTHxHEIGHT]
  scaling-wallpaper-check.py check OUT
Green changes at every pixel, so a picture that was resampled anywhere has
other values there. Red and blue count the columns and the rows, so a shift
shows too. "check" wants every pixel of every picture of the second screen in
OUT to be the pattern's.
"""
import os
import struct
import sys
import zlib

LABELS = ("100", "150", "125", "125-again", "100-again")


def pattern(width, height):
    rows = []
    for y in range(height):
        row = bytearray()
        for x in range(width):
            row += bytes((x & 255, 255 * ((x + y) & 1), y & 255))
        rows.append(bytes(row))
    return rows


def write_png(path, width, height):
    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind + data)))

    pixels = b"".join(b"\0" + row for row in pattern(width, height))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n"
                + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2,
                                             0, 0, 0))
                + chunk(b"IDAT", zlib.compress(pixels, 6))
                + chunk(b"IEND", b""))


def read_ppm(path):
    with open(path, "rb") as f:
        data = f.read()
    kind, size, top, pixels = data.split(b"\n", 3)
    if kind != b"P6" or top != b"255":
        raise ValueError(path + " is not a picture of the test screen")
    width, height = (int(v) for v in size.split())
    if len(pixels) != width * height * 3:
        raise ValueError(path + " is not complete")
    return width, height, pixels


def read_picture(out, label):
    path = os.path.join(out, "r5-screen-1-" + label)
    if os.path.exists(path + ".ppm"):
        return read_ppm(path + ".ppm")
    # qemu-multiscreen.py makes them PNG when it has PIL
    from PIL import Image
    image = Image.open(path + ".png").convert("RGB")
    return image.width, image.height, image.tobytes()


def check(out):
    failed = 0
    for label in LABELS:
        try:
            width, height, pixels = read_picture(out, label)
        except (OSError, ValueError, ImportError) as error:
            print("FAIL %s: %s" % (label, error))
            failed += 1
            continue
        wanted = b"".join(pattern(width, height))
        if pixels == wanted:
            print("PASS %s: all %d pixels are the picture's own"
                  % (label, width * height))
            continue
        failed += 1
        wrong = [i for i in range(width * height)
                 if pixels[i * 3:i * 3 + 3] != wanted[i * 3:i * 3 + 3]]
        first = wrong[0]
        print("FAIL %s: %d of %d pixels differ (%.2f %%), first at %d,%d: "
              "%s instead of %s"
              % (label, len(wrong), width * height,
                 100.0 * len(wrong) / (width * height), first % width,
                 first // width, tuple(pixels[first * 3:first * 3 + 3]),
                 tuple(wanted[first * 3:first * 3 + 3])))
        # a window on that screen is a rectangle, resampling is everywhere
        print("     between columns %d and %d, rows %d and %d"
              % (min(i % width for i in wrong), max(i % width for i in wrong),
                 wrong[0] // width, wrong[-1] // width))
    return 1 if failed else 0


def main():
    args = sys.argv[1:]
    if len(args) in (2, 3) and args[0] == "pattern":
        size = args[2] if len(args) == 3 else "1920x1080"
        width, height = (int(v) for v in size.split("x"))
        write_png(args[1], width, height)
        return 0
    if len(args) == 2 and args[0] == "check":
        return check(args[1])
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
