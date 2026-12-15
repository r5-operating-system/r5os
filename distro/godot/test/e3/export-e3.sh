#!/bin/bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step E3 (docs/design/GODOT-EDITOR.md): export the test project as an R5
# package with the editor given, on Linux or on R5.
#   export-e3.sh <editor> <template> <package.hpkg> [embed]
# <template> is the R5 debug template (used for debug and release); with
# "embed" the .pck goes into the program. Prints "godot-e3: export ..."
# and exits 0 when the package was written.
set -u
EDITOR="$1"
TEMPLATE="$2"
OUT="$3"
EMBED=false
[ "${4:-}" = embed ] && EMBED=true
HERE="$(cd "$(dirname "$0")" && pwd)"

WORK="${TMPDIR:-/tmp}/godot-e3-export-$$"
rm -rf "$WORK"
cp -r "$HERE/project" "$WORK"
sed -e "s|@TEMPLATE@|$TEMPLATE|g" -e "s|@EMBED@|$EMBED|g" \
	"$HERE/export_presets.cfg.in" >"$WORK/export_presets.cfg"
rm -f "$OUT"

LOG="$OUT.log"
"$EDITOR" --headless --path "$WORK" --import >"$LOG" 2>&1
"$EDITOR" --headless --path "$WORK" --export-debug "R5" "$OUT" >>"$LOG" 2>&1
status=$?
rm -rf "$WORK"
if [ "$status" != 0 ] || [ ! -s "$OUT" ]; then
	echo "godot-e3: export FAIL exit $status, log $LOG"
	grep -iE "error|fail" "$LOG" | head -10
	exit 1
fi
echo "godot-e3: export ok $OUT $(wc -c <"$OUT") bytes embed $EMBED"
