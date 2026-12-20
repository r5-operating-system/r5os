#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the Godot editor's program icon into distro/godot/Godot.rdef.

The icon is Godot's own logo, misc/logo/icon.svg of godot-r5 (Andrea
Calabró, CC-BY-4.0, Godot's COPYRIGHT.txt), turned into Haiku's vector
format (HVIF) with the HVIF writer of scripts/generate-r5-artwork.py, so it
is sharp at every size in the Deskbar and in Tracker. Haiku has no SVG or
PNG program icons (src/libs/icon/IconUtils.cpp).

The SVG is read as Godot writes it: paths with M, V, H, L, Q, C and Z
(absolute and relative) and circles, each with a solid fill. Anything else
stops the script, so a new logo is looked at before it is used.

    py scripts/generate-godot-icon.py <godot-r5>/misc/logo/icon.svg
    py scripts/generate-godot-icon.py --check <godot-r5>/misc/logo/icon.svg
    py scripts/generate-godot-icon.py --preview out.png <...>/icon.svg
"""

from __future__ import annotations

import argparse
import importlib.util
import pathlib
import re
import sys
import xml.etree.ElementTree as ET

ROOT = pathlib.Path(__file__).resolve().parent.parent
RDEF = ROOT / "distro" / "godot" / "Godot.rdef"

# Haiku draws an icon on a 64 by 64 grid.
ICON_GRID = 64.0
# Four cubic curves make a circle; the control points sit this far along
# the tangent, as a fraction of the radius.
CIRCLE_KAPPA = 0.5522847498

BEGIN = "// The icon below is written by scripts/generate-godot-icon.py.\n"
END = "// End of the written icon.\n"


def _artwork():
    """scripts/generate-r5-artwork.py, for its HVIF writer."""
    path = ROOT / "scripts" / "generate-r5-artwork.py"
    spec = importlib.util.spec_from_file_location("r5_artwork", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def _color(text: str | None) -> tuple[int, int, int, int]:
    match = re.fullmatch(r"#([0-9a-fA-F]{3}|[0-9a-fA-F]{6})", text or "")
    if match is None:
        raise SystemExit(f"icon.svg: fill {text!r} is not a #rgb or #rrggbb colour")
    digits = match.group(1)
    if len(digits) == 3:
        digits = "".join(c * 2 for c in digits)
    return (int(digits[0:2], 16), int(digits[2:4], 16), int(digits[4:6], 16), 0xFF)


def _path_rings(d: str) -> list[list[tuple]]:
    """The subpaths of an SVG path as closed rings of cubic segments
    (start, control 1, control 2, end)."""
    tokens = re.findall(r"[A-Za-z]|-?(?:\d+\.?\d*|\.\d+)", d)
    rings: list[list[tuple]] = []
    ring: list[tuple] = []
    start = current = (0.0, 0.0)
    command = None
    index = 0

    def number() -> float:
        nonlocal index
        if index >= len(tokens) or re.fullmatch(r"[A-Za-z]", tokens[index]):
            raise SystemExit(f"icon.svg: a number is missing in {d!r}")
        value = float(tokens[index])
        index += 1
        return value

    while index < len(tokens):
        token = tokens[index]
        if re.fullmatch(r"[A-Za-z]", token):
            command = token
            index += 1
            if command in "Zz":
                if ring:
                    if current != start:
                        ring.append((current, current, start, start))
                    rings.append(ring)
                ring = []
                current = start
                continue
        elif command is None or command in "Zz":
            raise SystemExit(f"icon.svg: a number without a command in {d!r}")
        relative = command.islower()
        base = current if relative else (0.0, 0.0)
        kind = command.upper()
        if kind == "M":
            if ring:
                raise SystemExit("icon.svg: a subpath that is not closed")
            current = start = (base[0] + number(), base[1] + number())
            # Numbers after a moveto are linetos.
            command = "l" if relative else "L"
        elif kind in "HV":
            value = number()
            if kind == "H":
                end = (base[0] + value, current[1])
            else:
                end = (current[0], base[1] + value)
            ring.append((current, current, end, end))
            current = end
        elif kind == "L":
            end = (base[0] + number(), base[1] + number())
            ring.append((current, current, end, end))
            current = end
        elif kind == "Q":
            control = (base[0] + number(), base[1] + number())
            end = (base[0] + number(), base[1] + number())
            # The same curve as a cubic.
            c1 = (current[0] + 2 / 3 * (control[0] - current[0]),
                  current[1] + 2 / 3 * (control[1] - current[1]))
            c2 = (end[0] + 2 / 3 * (control[0] - end[0]),
                  end[1] + 2 / 3 * (control[1] - end[1]))
            ring.append((current, c1, c2, end))
            current = end
        elif kind == "C":
            c1 = (base[0] + number(), base[1] + number())
            c2 = (base[0] + number(), base[1] + number())
            end = (base[0] + number(), base[1] + number())
            ring.append((current, c1, c2, end))
            current = end
        else:
            raise SystemExit(f"icon.svg: path command {command!r} is not read here")
    if ring:
        raise SystemExit("icon.svg: a subpath that is not closed")
    return rings


def _circle_ring(cx: float, cy: float, r: float) -> list[tuple]:
    k = CIRCLE_KAPPA * r
    right, bottom, left, top = (cx + r, cy), (cx, cy + r), (cx - r, cy), (cx, cy - r)
    return [
        (right, (cx + r, cy + k), (cx + k, cy + r), bottom),
        (bottom, (cx - k, cy + r), (cx - r, cy + k), left),
        (left, (cx - r, cy - k), (cx - k, cy - r), top),
        (top, (cx + k, cy - r), (cx + r, cy - k), right),
    ]


def read_logo(svg: pathlib.Path) -> tuple[float, list[tuple[tuple[int, int, int, int], list[list[tuple]]]]]:
    """The logo's size and its shapes in drawing order, as (fill, rings)."""
    ns = "{http://www.w3.org/2000/svg}"
    root = ET.parse(svg).getroot()
    width, height = float(root.get("width")), float(root.get("height"))
    if width != height:
        raise SystemExit("icon.svg is not square")
    shapes = []

    def walk(element, fill):
        fill = element.get("fill", fill)
        tag = element.tag.replace(ns, "")
        if tag == "path":
            shapes.append((_color(fill), _path_rings(element.get("d"))))
        elif tag == "circle":
            ring = _circle_ring(float(element.get("cx")), float(element.get("cy")), float(element.get("r")))
            shapes.append((_color(fill), [ring]))
        elif tag not in ("svg", "g"):
            raise SystemExit(f"icon.svg: element {tag!r} is not read here")
        for child in element:
            walk(child, fill)

    walk(root, None)
    return width, shapes


def logo_hvif(svg: pathlib.Path, art) -> bytes:
    size, shapes = read_logo(svg)
    scale = ICON_GRID / size
    # Shapes of one colour that follow each other (the eyes, the pupils)
    # become one HVIF shape on several paths.
    merged: list[tuple[tuple[int, int, int, int], list[list[tuple]]]] = []
    for fill, rings in shapes:
        if merged and merged[-1][0] == fill:
            merged[-1][1].extend(rings)
        else:
            merged.append((fill, list(rings)))
    styles: list[tuple[int, int, int, int]] = []
    paths: list[bytes] = []
    shape_bytes: list[bytes] = []
    for fill, rings in merged:
        if fill not in styles:
            styles.append(fill)
        indices = []
        for ring in rings:
            if len(ring) > 255:
                raise SystemExit("icon.svg: a subpath with more than 255 points")
            indices.append(len(paths))
            # _hvif_ring() takes, per point, the point, its out control and
            # the next point's in control: a cubic segment without its end.
            paths.append(art._hvif_ring([seg[:3] for seg in ring], scale, reverse=False))
        # SHAPE_TYPE_PATH_SOURCE, the style, the paths, no flags.
        shape_bytes.append(bytes([10, styles.index(fill), len(indices), *indices, 0]))
    if max(len(styles), len(paths), len(shape_bytes)) > 255:
        raise SystemExit("icon.svg has too many parts for one HVIF")
    blob = b"ncif" + bytes([len(styles)])
    for r, g, b, a in styles:
        # STYLE_TYPE_SOLID_COLOR: red, green, blue, alpha.
        blob += bytes([1, r, g, b, a])
    blob += bytes([len(paths)]) + b"".join(paths)
    blob += bytes([len(shape_bytes)]) + b"".join(shape_bytes)
    return blob


def written_rdef(text: str, hvif: bytes, art) -> str:
    start = text.find(BEGIN)
    end = text.find(END)
    if start < 0 or end < start:
        raise SystemExit(f"{RDEF} has no written icon block")
    block = BEGIN + "resource vector_icon {\n" + art._hvif_hex(hvif) + "\n};\n" + END
    return text[:start] + block + text[end + len(END):]


def preview(svg: pathlib.Path, out: pathlib.Path, side: int = 256) -> None:
    """The rings this script read, filled with Pillow, to compare with
    Godot's icon.png by eye."""
    from PIL import Image, ImageDraw

    size, shapes = read_logo(svg)
    scale = side / size
    image = Image.new("RGBA", (side, side), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)
    for fill, rings in shapes:
        for ring in rings:
            points = []
            for p0, c1, c2, p1 in ring:
                for step in range(16):
                    t = step / 16
                    u = 1 - t
                    x = u**3 * p0[0] + 3 * u * u * t * c1[0] + 3 * u * t * t * c2[0] + t**3 * p1[0]
                    y = u**3 * p0[1] + 3 * u * u * t * c1[1] + 3 * u * t * t * c2[1] + t**3 * p1[1]
                    points.append((x * scale, y * scale))
            draw.polygon(points, fill=fill)
    image.save(out)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("svg", type=pathlib.Path, help="misc/logo/icon.svg of godot-r5")
    parser.add_argument("--check", action="store_true", help="fail when Godot.rdef is not what this writes")
    parser.add_argument("--preview", type=pathlib.Path, help="also write a PNG of the shapes read")
    args = parser.parse_args()
    art = _artwork()
    hvif = logo_hvif(args.svg, art)
    text = RDEF.read_text(encoding="utf-8")
    new = written_rdef(text, hvif, art)
    if args.preview:
        preview(args.svg, args.preview)
    if args.check:
        if new != text:
            print(f"{RDEF} is not what scripts/generate-godot-icon.py writes", file=sys.stderr)
            return 1
        print(f"ok: distro/godot/Godot.rdef ({len(hvif)} bytes of HVIF)")
        return 0
    if new != text:
        RDEF.write_text(new, encoding="utf-8", newline="\n")
        print(f"wrote distro/godot/Godot.rdef ({len(hvif)} bytes of HVIF)")
    else:
        print(f"unchanged: distro/godot/Godot.rdef ({len(hvif)} bytes of HVIF)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
