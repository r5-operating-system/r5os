#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the Godot editor's program icon into distro/godot/Godot.rdef, and the
icon of project.godot files into distro/godot/x-godot-project.rdef.

The icon is Godot's own logo, misc/logo/icon.svg of godot-r5 (Andrea
Calabró, CC-BY-4.0, Godot's COPYRIGHT.txt), turned into Haiku's vector
format (HVIF) with the HVIF writer of scripts/generate-r5-artwork.py, so it
is sharp at every size in the Deskbar and in Tracker. Haiku has no SVG or
PNG program icons (src/libs/icon/IconUtils.cpp).

It stands on Haiku's floor axes like R5's other icons (owner, 22 Dec 2026,
docs/design/ICON-PERSPECTIVE.md, section 21, "G1"): the logo's own curves,
placed by a matrix, are the front of a board; R5 adds the board's sides, a
gradient in the blue, the black line round it and the shadow
(scripts/floor_icon.py). CC-BY-4.0 asks to say that the logo was changed:
both rdefs and THIRD_PARTY_NOTICES.md do.

A project file is Haiku's empty sheet with that board on it (owner, 1 Jan
2027, #5592), as a font is the sheet with FontDemo's A
(scripts/generate-file-type-icons.py).

The SVG is read as Godot writes it: paths with M, V, H, L, Q, C and Z
(absolute and relative) and circles, each with a solid fill. Anything else
stops the script, so a new logo is looked at before it is used.

    py scripts/generate-godot-icon.py <godot-r5>/misc/logo/icon.svg
    py scripts/generate-godot-icon.py --check <godot-r5>/misc/logo/icon.svg
    py scripts/generate-godot-icon.py --preview out.png <...>/icon.svg
                                      also draw the flat shapes it read
"""

from __future__ import annotations

import argparse
import importlib.util
import math
import pathlib
import re
import sys
import xml.etree.ElementTree as ET

ROOT = pathlib.Path(__file__).resolve().parent.parent
RDEF = ROOT / "distro" / "godot" / "Godot.rdef"
PROJECT_RDEF = ROOT / "distro" / "godot" / "x-godot-project.rdef"

# Haiku draws an icon on a 64 by 64 grid.
ICON_GRID = 64.0
# Four cubic curves make a circle; the control points sit this far along
# the tangent, as a fraction of the radius.
CIRCLE_KAPPA = 0.5522847498

# The board: the front corner on the floor, its width along the left floor
# axis, its height and its thickness along the right floor axis.
FRONT = (42.5, 62.0)
BOARD_WIDTH, BOARD_HEIGHT, BOARD_DEPTH = 44.0, 42.5, 6.0
GODOT_BLUE = (0x47, 0x8C, 0xBF, 0xFF)
WHITE = (0xFF, 0xFF, 0xFF, 0xFF)
FRONT_BLUE = ((112, 184, 238), (58, 124, 178))      # top, bottom
# A side that faces up catches the light; the others are in the shade.
SIDES = {GODOT_BLUE: ((168, 214, 248), (34, 78, 120)),
         WHITE: ((255, 255, 255), (176, 184, 196))}
FACES_UP = 0.55         # how far a side's normal must point up for that
FLATTEN_ERROR = 0.05    # units, for the sides and the black line
# Where the board stands on the sheet of a project file.
ON_SHEET = (0.62, 11, 10)
SHARPEST_MITRE = 0.8    # a corner sharper than this (cosine) gets a flat end

BEGIN = "// The icon below is written by scripts/generate-godot-icon.py.\n"
END = "// End of the written icon.\n"


def _load(name: str, file: str):
    spec = importlib.util.spec_from_file_location(name, ROOT / "scripts" / file)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def _artwork():
    """scripts/generate-r5-artwork.py, for its HVIF writer."""
    return _load("r5_artwork", "generate-r5-artwork.py")


floor = _load("floor_icon", "floor_icon.py")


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


def logo_hvif(svg: pathlib.Path, art, styled=None) -> bytes:
    """The flat logo; `styled` gives other HVIF style bytes for a fill."""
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
        blob += (styled or {}).get((r, g, b, a), bytes([1, r, g, b, a]))
    blob += bytes([len(paths)]) + b"".join(paths)
    blob += bytes([len(shape_bytes)]) + b"".join(shape_bytes)
    return blob


def _simplified(points, error):
    """Ramer-Douglas-Peucker on an open line."""
    if len(points) < 3:
        return points
    (ax, ay), (bx, by) = points[0], points[-1]
    length = math.hypot(bx - ax, by - ay)
    far, at = 0.0, 0
    for i, (x, y) in enumerate(points):
        away = (abs((bx - ax) * (ay - y) - (ax - x) * (by - ay)) / length
                if length > 1e-6 else math.hypot(x - ax, y - ay))
        if away > far:
            far, at = away, i
    if far <= error:
        return [points[0], points[-1]]
    return _simplified(points[:at + 1], error)[:-1] + _simplified(points[at:], error)


def _polygon(ring, scale):
    """A ring of cubic segments as a polygon on the icon's grid."""
    points = []
    for p0, c1, c2, p1 in ring:
        for step in range(12):
            t = step / 12
            u = 1 - t
            point = tuple(scale * (u**3 * p0[k] + 3 * u * u * t * c1[k]
                          + 3 * u * t * t * c2[k] + t**3 * p1[k]) for k in (0, 1))
            if not points or math.dist(points[-1], point) > 0.02:
                points.append(point)
    if math.dist(points[0], points[-1]) < 0.02:
        points.pop()
    half = len(points) // 2
    return (_simplified(points[:half + 1], FLATTEN_ERROR)[:-1]
            + _simplified(points[half:] + points[:1], FLATTEN_ERROR)[:-1])


def _normals(polygon):
    """The outward unit normal of each edge (i to i + 1)."""
    count = len(polygon)
    sign = 1 if floor.area(polygon) > 0 else -1
    out = []
    for i, (ax, ay) in enumerate(polygon):
        bx, by = polygon[(i + 1) % count]
        length = math.hypot(bx - ax, by - ay) or 1
        out.append((sign * (by - ay) / length, -sign * (bx - ax) / length))
    return out


def _black_line(polygon):
    """The polygon pushed out by the black line's width. A sharp corner gets
    a flat end; a notch narrower than the line leaves no loop."""
    by = floor.OUTLINE
    count = len(polygon)
    normals = _normals(polygon)
    out = []
    for i, (x, y) in enumerate(polygon):
        n0, n1 = normals[i - 1], normals[i]
        mx, my = n0[0] + n1[0], n0[1] + n1[1]
        length = math.hypot(mx, my)
        cos = length / 2        # of half the angle between the normals
        if cos < SHARPEST_MITRE:
            moved = [(x + n[0] * by, y + n[1] * by) for n in (n0, n1)]
        else:
            moved = [(x + mx / length * by / cos, y + my / length * by / cos)]
        for point in moved:
            if min(_distance(point, polygon[k], polygon[(k + 1) % count])
                   for k in range(count)) > by * 0.93:
                out.append(point)
    return out


def _distance(p, a, b):
    dx, dy = b[0] - a[0], b[1] - a[1]
    t = ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / ((dx * dx + dy * dy) or 1)
    t = max(0, min(1, t))
    return math.dist(p, (a[0] + t * dx, a[1] + t * dy))


def _sides(polygon):
    """The board's sides the viewer sees behind `polygon`, as (strip, faces
    up): one strip for each run of edges alike, so few shapes."""
    count = len(polygon)
    ahead = floor.V
    kinds = [None if n[0] * ahead[0] + n[1] * ahead[1] <= 1e-6 else n[1] < -FACES_UP
             for n in _normals(polygon)]
    first = next((i for i in range(count) if kinds[i] != kinds[i - 1]), 0)
    out = []
    i = 0
    while i < count:
        kind, j = kinds[(first + i) % count], i
        while j < count and kinds[(first + j) % count] == kind:
            j += 1
        if kind is not None:
            edge = [polygon[(first + k) % count] for k in range(i, j + 1)]
            back = [(x + BOARD_DEPTH * ahead[0], y + BOARD_DEPTH * ahead[1]) for x, y in edge]
            out.append((edge + back[::-1], kind))
        i = j
    return out


def board_hvif(svg: pathlib.Path, art) -> bytes:
    """The logo as a board that stands on Haiku's floor."""
    size, shapes = read_logo(svg)
    scale = ICON_GRID / size
    # Godot's logo: the white line between head and jaw, then the head and
    # the jaw in blue, over it the eyes. The board has the outline of those
    # three.
    if (len(shapes) < 2 or shapes[0][0] != WHITE or len(shapes[0][1]) != 1
            or shapes[1][0] != GODOT_BLUE or len(shapes[1][1]) != 2):
        raise SystemExit("icon.svg: not a white line and a blue head and jaw; look at the new logo first")
    line = _polygon(shapes[0][1][0], scale)
    head, jaw = (_polygon(ring, scale) for ring in shapes[1][1])
    if min(y for _, y in head) > min(y for _, y in jaw):
        head, jaw = jaw, head
    xs = [x for x, _ in head + jaw]
    ys = [y for _, y in head + jaw]
    right, bottom = max(xs), max(ys)
    across, down = BOARD_WIDTH / (right - min(xs)), BOARD_HEIGHT / (bottom - min(ys))
    # From the logo to the board's front.
    a, b = -across * floor.U[0], -across * floor.U[1]
    matrix = (a, b, 0.0, down, FRONT[0] - a * right, FRONT[1] - b * right - down * bottom)

    def placed(polygon):
        return [(a * x + matrix[4], b * x + down * y + matrix[5]) for x, y in polygon]

    fl = floor.Floor(FRONT)
    corners = [(across * (right - x), v, down * (bottom - y))
               for x, y in head + jaw for v in (0, BOARD_DEPTH)]
    parts = [(fl.cast(corners), floor.SHADOW)]
    bodies = [(placed(line), WHITE), (placed(jaw), GODOT_BLUE), (placed(head), GODOT_BLUE)]
    sides = []
    for number, (polygon, fill) in enumerate(bodies):
        parts.append((_black_line(polygon), floor.BLACK))
        for strip, up in _sides(polygon):
            # The white line lies on the jaw, so the jaw has no top to see.
            if number == 1 and up:
                continue
            parts.append((_black_line(strip), floor.BLACK))
            sides.append((strip, SIDES[fill][0 if up else 1]))
    parts += [(strip, floor.solid(colour)) for strip, colour in sides]
    blue = floor.style_bytes(("linear", min(ys), max(ys), *FRONT_BLUE))
    return floor.icon(parts, [(logo_hvif(svg, art, {GODOT_BLUE: blue}), matrix)])


def project_hvif(board: bytes) -> bytes:
    """Haiku's sheet for a file without a picture, with the board on it."""
    sheet = _load("file_type_icons", "generate-file-type-icons.py").haiku_type_icon("application.super")
    return floor.icon((), [(sheet, floor.IDENTITY), (board, floor.scaled(*ON_SHEET))])


def written_rdef(text: str, hvif: bytes, art, resource: str = " vector_icon") -> str:
    start = text.find(BEGIN)
    end = text.find(END)
    if start < 0 or end < start:
        raise SystemExit(f"no written icon block for resource{resource}")
    block = BEGIN + f"resource{resource} {{\n" + art._hvif_hex(hvif) + "\n};\n" + END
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
    parser.add_argument("--check", action="store_true", help="fail when an rdef is not what this writes")
    parser.add_argument("--preview", type=pathlib.Path, help="also write a PNG of the shapes read")
    args = parser.parse_args()
    art = _artwork()
    board = board_hvif(args.svg, art)
    if args.preview:
        preview(args.svg, args.preview)
    status = 0
    for path, resource, hvif in (
            (RDEF, " vector_icon", board),
            (PROJECT_RDEF, "(7, \"META:ICON\") #'VICN' array", project_hvif(board))):
        text = path.read_text(encoding="utf-8")
        new = written_rdef(text, hvif, art, resource)
        name = f"distro/godot/{path.name} ({len(hvif)} bytes of HVIF)"
        if new == text:
            print(f"ok: {name}")
        elif args.check:
            print(f"{path} is not what scripts/generate-godot-icon.py writes", file=sys.stderr)
            status = 1
        else:
            path.write_text(new, encoding="utf-8", newline="\n")
            print(f"wrote {name}")
    return status


if __name__ == "__main__":
    sys.exit(main())
