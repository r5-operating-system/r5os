#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G0 in the guest: put the template and this folder in the home, then
# run this script. Every Godot line with "godot-g0:" also goes to
# /dev/dprintf, so the host sees it in the serial log.
#   GODOT   the template (default: godot.r5.template_debug.x86_64 next to this folder)
#   G0_CRASH=1  also run the crash test (the crash report window then appears)
HERE="$(cd "$(dirname "$0")" && pwd)"
GODOT="${GODOT:-$HERE/../godot.r5.template_debug.x86_64}"
say() { echo "$1"; echo "$1" > /dev/dprintf; }

chmod +x "$GODOT" 2>/dev/null || true
say "godot-g0: version $("$GODOT" --headless --version 2>&1 | tail -1)"

LOG="${TMPDIR:-/tmp}/godot-g0.log"
"$GODOT" --headless --path "$HERE" --script res://g0_test.gd >"$LOG" 2>&1
code=$?
cat "$LOG"
grep "godot-g0:" "$LOG" | while IFS= read -r line; do
	echo "$line" > /dev/dprintf
done
say "godot-g0: exit $code"

if [ "${G0_CRASH:-0}" = 1 ]; then
	# Its pid is its team id: match it with the debug_server lines in the
	# syslog ("Thread ... entered the debugger", "Killing team ...").
	"$GODOT" --headless --path "$HERE" --script res://g0_test.gd -- --crash &
	team=$!
	say "godot-g0: crash-team $team"
	wait "$team"
	say "godot-g0: crash-exit $?"
fi
