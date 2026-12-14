#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G4 on hardware (docs/design/GODOT.md): a game controller, over USB
# and over Bluetooth, with a person pressing buttons. Put the template and
# this folder in ~/godot and run this script from a Terminal on the
# desktop; the window says what to do. It takes about 5 minutes per
# controller; a round without a controller is skipped after a minute.
# Every "godot-g4:" line goes to the screen, to /dev/dprintf (the syslog)
# and to ~/godot-g4/g4.log, which scripts/read-stick-logs.py copies.
#   GODOT  the template (default: godot.r5.template_debug.x86_64 next to this folder)
#   OUT    where the log goes (default: ~/godot-g4)
HERE="$(cd "$(dirname "$0")" && pwd)"
GODOT="${GODOT:-$HERE/../godot.r5.template_debug.x86_64}"
OUT="${OUT:-$HOME/godot-g4}"

chmod +x "$GODOT" 2>/dev/null || true
rm -rf "${OUT:?}"
mkdir -p "$OUT"
say() { echo "$1"; echo "$1" > /dev/dprintf; echo "$1" >>"$OUT/g4.log"; }
say "godot-g4: version $("$GODOT" --headless --version 2>&1 | tail -1)"

LOG="$OUT/godot.log"
"$GODOT" --path "$HERE" --script res://g4_controller.gd >"$LOG" 2>&1 &
team=$!
seen=0
while :; do
	running=1
	kill -0 "$team" 2>/dev/null || running=0
	total=$(wc -l <"$LOG")
	if [ "$total" -gt "$seen" ]; then
		sed -n "$((seen + 1)),${total}p" "$LOG" | grep "godot-g4:" | while IFS= read -r line; do
			say "$line"
		done
		seen=$total
	fi
	[ "$running" = 0 ] && break
	sleep 0.2
done
wait "$team"
code=$?
if [ "$code" != 0 ] && ! grep -q "godot-g4: done" "$LOG"; then
	grep -v "godot-g4:" "$LOG" | tail -n 25 | while IFS= read -r line; do
		say "godot-g4: log $line"
	done
fi
say "godot-g4: exit $code"
