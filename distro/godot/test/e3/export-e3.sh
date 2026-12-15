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

# A new folder of its own (mktemp -d), and the project's contents copied
# into it: "cp -r project WORK" into a WORK that is already there makes
# WORK/project, and the editor then finds no project.godot.
WORK="$(mktemp -d "${TMPDIR:-/tmp}/godot-e3-export-XXXXXX")" || {
	echo "godot-e3: export FAIL no temporary folder in ${TMPDIR:-/tmp} ($(ls -ld "${TMPDIR:-/tmp}" 2>&1))"
	exit 1
}
listing() { # <label> <folder>
	ls -la "$2" 2>&1 | head -20 | sed "s|^|godot-e3: export $1: |"
}
if ! cp -r "$HERE/project/." "$WORK/" || [ ! -f "$WORK/project.godot" ]; then
	echo "godot-e3: export FAIL the project was not copied to $WORK"
	listing source "$HERE/project"
	listing work "$WORK"
	rm -rf "$WORK"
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

# Before each editor run: the project must still be there.
project_there() { # <step>
	[ -f "$WORK/project.godot" ] && return 0
	echo "godot-e3: export FAIL project.godot gone from $WORK before the $1"
	listing work "$WORK"
	listing parent "$(dirname "$WORK")"
	return 1
}

LOG="$OUT.log"
project_there import || exit 1
# What getcwd() gives the editor here (DirAccessUnix goes back to it).
echo "godot-e3: export folder $WORK getcwd $(/bin/pwd -P 2>&1)"
"$EDITOR" --headless --path "$WORK" --import >"$LOG" 2>&1
import_status=$?
project_there export || { tail -30 "$LOG" | sed 's/^/godot-e3: export log: /'; exit 1; }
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
