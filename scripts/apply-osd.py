#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Hook the on-screen level, osd_server, into the build (air/OS group 6,
docs/design/AIROS-G6-KEYS.md, "Level on the screen").

The sources are in distro/rest (copied by apply-rest-native.py):
src/servers/osd, headers/private/osd, src/bin/screenmode, src/bin/setvolume.cpp
and data/launch/r5-osd. This script only adds the SubInclude line and the
server to the image; the launch file and its package line are in
distro/desktop/build/jam/packages/Haiku. Fails loudly if an anchor is
missing.
"""
from __future__ import annotations

import pathlib
import sys

HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path.home() / "r5os/haiku")


def insert_once(path: pathlib.Path, anchor: str, line: str, tag: str) -> None:
	text = path.read_text(encoding="utf-8")
	if line in text:
		print(f"already {path.name} ({tag})")
	elif anchor not in text:
		raise SystemExit(f"pattern not found in {path} ({tag})")
	else:
		path.write_text(text.replace(anchor, anchor + line, 1), encoding="utf-8")
		print(f"patched {path} ({tag})")
	if path.read_text(encoding="utf-8").count(line) != 1:
		raise SystemExit(f"{path}: {tag} is not there exactly once")


def main() -> int:
	for relative in ("src/servers/osd/Jamfile", "src/servers/osd/osd_server.rdef",
			"headers/private/osd/OnScreenDisplay.h"):
		if not (HAIKU / relative).is_file():
			raise SystemExit(f"missing {HAIKU / relative}: run apply-rest-native.py first")
	insert_once(HAIKU / "src/servers/Jamfile",
		"SubInclude HAIKU_TOP src servers notification ;\n",
		"SubInclude HAIKU_TOP src servers osd ;\n", "osd jam")
	insert_once(HAIKU / "build/jam/images/definitions/minimum",
		"\tnotification_server\n", "\tosd_server\n", "osd_server in SYSTEM_SERVERS")
	return 0


if __name__ == "__main__":
	raise SystemExit(main())
