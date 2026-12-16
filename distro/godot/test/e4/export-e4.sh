#!/bin/bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step E4 (docs/design/GODOT-EDITOR.md), on the host: export e4/project to
# $GODOT_SRC/out/e4/e4.pck with the headless Linux editor that
# scripts/godot-g6-export.sh builds from the pinned commit, as a developer
# on Linux would. The packaged templates run only their own pack, so the
# guest test puts this .pck next to each template (run-e4.sh).
#   distro/godot/test/e4/export-e4.sh
# GODOT_SRC   R5's Godot build directory (default /home/nickr/r5os/godot-build)
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../../.." && pwd)"
GODOT_SRC="${GODOT_SRC:-/home/nickr/r5os/godot-build}"
# shellcheck source=/dev/null
. "$ROOT/distro/godot/godot-r5.ref"
EDITOR_SRC="$GODOT_SRC/godot-r5-linux-editor"
EDITOR="$EDITOR_SRC/bin/godot.linuxbsd.editor.x86_64"
if [ ! -x "$EDITOR" ] || [ "$(cat "$EDITOR_SRC/bin/built-from" 2>/dev/null || true)" != "$GODOT_R5_COMMIT" ]; then
	echo "no Linux editor at $GODOT_R5_COMMIT in $EDITOR_SRC: run scripts/godot-g6-export.sh first" >&2
	exit 1
fi
OUT="$GODOT_SRC/out/e4"
mkdir -p "$OUT"
WORK="$GODOT_SRC/e4-export"
rm -rf "${WORK:?}"
cp -r "$HERE/project" "$WORK"
# The preset Godot's editor writes for "Linux" with "Export PCK/ZIP": no
# template is needed for a pack (editor_node.cpp, pack_only).
cat >"$WORK/export_presets.cfg" <<'PRESET'
[preset.0]
name="Linux"
platform="Linux"
runnable=true
dedicated_server=false
custom_features=""
export_filter="all_resources"
include_filter=""
exclude_filter=""
export_path=""

[preset.0.options]
PRESET
rm -f "$OUT/e4.pck"
"$EDITOR" --headless --path "$WORK" --import >"$GODOT_SRC/e4-import.log" 2>&1 || true
"$EDITOR" --headless --path "$WORK" --export-pack "Linux" "$OUT/e4.pck" >"$GODOT_SRC/e4-export.log" 2>&1 || true
if [ ! -s "$OUT/e4.pck" ]; then
	echo "the export failed; logs: $GODOT_SRC/e4-import.log, $GODOT_SRC/e4-export.log" >&2
	tail -20 "$GODOT_SRC/e4-export.log" >&2
	exit 1
fi
rm -rf "${WORK:?}"
echo "exported: $OUT/e4.pck ($(stat -c %s "$OUT/e4.pck") bytes)"
