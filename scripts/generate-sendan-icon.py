#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Generate Sendan's HVIF icon (docs/design/MAIL.md, decision 25).

The flat paths come from scripts/build_sendan_svg.py (the same geometry as
distro/artwork/sendan-icon.svg), each shape with HVIF's perspective
transformer, as Writan's icon is made (scripts/generate-writan-icons.py,
whose HVIF writer this script uses). One drawing for every size. No black
outline: the owner's choice. GPL-3.0-or-later like Writan's icon, because it
uses the R5 pebble colours.

Writes distro/artwork/sendan-icon.hvif and the vector_icon of
distro/apps/sendan/Sendan.rdef, in a GPL-3.0-or-later snippet. Run from the
repository root or from scripts/.
"""
from __future__ import annotations

import importlib.util
import pathlib
import sys

SCRIPTS = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(SCRIPTS))

import build_sendan_svg as design  # noqa: E402
import build_writan_svg as writan  # noqa: E402

_spec = importlib.util.spec_from_file_location("writan_icons",
	SCRIPTS / "generate-writan-icons.py")
icons = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(icons)

ROOT = SCRIPTS.parent
APP_HVIF = ROOT / "distro" / "artwork" / "sendan-icon.hvif"
APP_RDEF = ROOT / "distro" / "apps" / "sendan" / "Sendan.rdef"


def build_app_icon() -> bytes:
	scale = 64.0 / writan.S
	pebble = [(0.0, (0x00, 0x84, 0xFF)), (0.45, (0x38, 0x98, 0xFF)),
		(0.72, (0x65, 0xB8, 0x91)), (1.0, (0xFF, 0xB8, 0x00))]
	styles = [
		icons.solid(0x00, 0x00, 0x00, 41),                         # 0 .16
		icons.solid(0x00, 0x00, 0x00, 56),                         # 1 .22
		icons.solid(0x00, 0x00, 0x00, 31),                         # 2 .12
		icons.gradient(icons.linear(*writan.TILE_GRADIENT, scale),
			[(0.0, (0xFF, 0xFF, 0xFF)), (0.55, (0xF6, 0xF6, 0xF7)),
			(1.0, (0xE8, 0xE8, 0xEB))]),                          # 3 tile
		icons.solid(0x00, 0x00, 0x00, 51),                         # 4 .2
		icons.gradient(icons.linear(*design.ENV_GRADIENT, scale),
			pebble),                                               # 5 envelope
	]
	transform = icons.perspective(writan.M, scale)
	paths = []
	shapes = []

	def add(style: int, subpaths: list) -> None:
		indices = []
		for subpath in subpaths:
			indices.append(len(paths))
			paths.append(icons.path_bytes(
				icons.subpath_points(subpath, scale), True))
		shapes.append(bytes([icons.SHAPE_PATH, style, len(indices), *indices,
			icons.SHAPE_FLAG_TRANSFORMERS, 1]) + transform)

	add(0, writan.shadow_far)
	add(1, writan.shadow_near)
	# The tile's thin line (.12) is the outer half of its stroke.
	add(2, writan.rrect(-0.5, -0.5, 200.5, 200.5, 14.5))
	add(3, writan.tile)
	add(2, design.env_shadow_soft)
	add(4, design.env_shadow)
	add(5, design.env)
	return icons.hvif(styles, paths, shapes)


def main() -> None:
	app = build_app_icon()
	APP_HVIF.write_bytes(app)
	rdef = APP_RDEF.read_text(encoding="utf-8")
	block = ("// SPDX-SnippetBegin\n"
		"// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors\n"
		"// SPDX-License-Identifier: GPL-3.0-or-later\n"
		"// Sendan's icon (distro/artwork/sendan-icon.svg), made by\n"
		"// scripts/generate-sendan-icon.py.\n"
		"resource vector_icon {\n" + icons.hvif_hex(app) + "\n};\n"
		"// SPDX-SnippetEnd\n")
	rdef = icons.replace_block(rdef,
		r"(// SPDX-SnippetBegin\n(?://[^\n]*\n)*)?(//[^\n]*\n)*"
		r"resource vector_icon \{.*?\};\n(// SPDX-SnippetEnd\n)?", block)
	APP_RDEF.write_text(rdef, encoding="utf-8", newline="\n")
	print(f"{APP_HVIF.name}: {len(app)} bytes")


if __name__ == "__main__":
	main()
