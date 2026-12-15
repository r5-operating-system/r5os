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
# Absolute paths: the editor runs from the project copy.
absolute() { case "$1" in /*) echo "$1" ;; *) echo "$(pwd)/$1" ;; esac; }
EDITOR="$(absolute "$EDITOR")"
TEMPLATE="$(absolute "$TEMPLATE")"
OUT="$(absolute "$OUT")"

WORK="${TMPDIR:-/tmp}/godot-e3-export-$$"
rm -rf "$WORK"
if ! cp -r "$HERE/project" "$WORK"; then
	echo "godot-e3: export FAIL cannot copy the project to $WORK ($(ls -ld "$(dirname "$WORK")" 2>&1))"
	exit 1
fi
# The editor goes back to its working folder after every change_dir()
# (DirAccessUnix); one it cannot enter fails them all. Log it, and run the
# editor from the project copy.
if ! cd "$(pwd)" 2>/dev/null; then
	echo "godot-e3: export note: the working folder $(pwd) cannot be entered"
fi
cd "$WORK" || exit 1
sed -e "s|@TEMPLATE@|$TEMPLATE|g" -e "s|@EMBED@|$EMBED|g" \
	"$HERE/export_presets.cfg.in" >"$WORK/export_presets.cfg"
rm -f "$OUT"

LOG="$OUT.log"
"$EDITOR" --headless --path "$WORK" --import >"$LOG" 2>&1
import_status=$?
echo "--- import exit $import_status; export:" >>"$LOG"
"$EDITOR" --headless --path "$WORK" --export-debug "R5" "$OUT" >>"$LOG" 2>&1
status=$?
echo "--- export exit $status" >>"$LOG"
if [ "$status" != 0 ] || [ ! -s "$OUT" ]; then
	echo "godot-e3: export FAIL exit $status (import exit $import_status), log $LOG"
	tail -30 "$LOG" | sed 's/^/godot-e3: export log: /'
	# What else was going on: other Godot programs (a game still running,
	# an editor left over), free memory, the project copy and its cache.
	ps 2>/dev/null | grep -iE "godot|E3 Game" | grep -v grep | sed 's/^/godot-e3: export ps: /'
	{ sysinfo -mem 2>/dev/null || free 2>/dev/null; } | head -6 | sed 's/^/godot-e3: export memory: /'
	ls -la "$WORK" "$WORK/.godot" 2>&1 | head -20 | sed 's/^/godot-e3: export work: /'
	rm -rf "$WORK"
	exit 1
fi
rm -rf "$WORK"
echo "godot-e3: export ok $OUT $(wc -c <"$OUT") bytes embed $EMBED"
