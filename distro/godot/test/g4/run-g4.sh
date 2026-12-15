#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G4 on hardware (docs/design/GODOT.md): a game controller, over USB
# and over Bluetooth, with a person pressing buttons. Put the template and
# this folder in ~/godot and run this script from a Terminal on the
# desktop:
#   sh ~/godot/g4/run-g4.sh
# The window says what to do. It takes about 3 minutes per controller; a
# round without a controller is skipped (USB and the extra round after a
# minute, Bluetooth after three). After 30 minutes the run is stopped and
# says "godot-g4: timeout". Every "godot-g4:" line goes to the screen, to
# /dev/dprintf (the syslog) and to ~/godot-g4/run-<n>/g4.log; an earlier
# run keeps its own folder. scripts/read-stick-logs.py copies ~/godot-g4.
#   GODOT  the template (default: godot.r5.template_debug.x86_64 next to this folder)
#   OUT    the folder for the runs (default: ~/godot-g4)
#   LIMIT  seconds before the run is stopped (default 1800)
HERE="$(cd "$(dirname "$0")" && pwd)"
GODOT="${GODOT:-$HERE/../godot.r5.template_debug.x86_64}"
BASE="${OUT:-$HOME/godot-g4}"
LIMIT="${LIMIT:-1800}"

chmod +x "$GODOT" 2>/dev/null || true
# Each run gets the next free run-<n>, so an earlier run is kept.
n=1
while [ -e "$BASE/run-$n" ]; do
	n=$((n + 1))
done
OUT="$BASE/run-$n"
mkdir -p "$OUT"
say() { echo "$1"; echo "$1" > /dev/dprintf; echo "$1" >>"$OUT/g4.log"; }
say "godot-g4: version $("$GODOT" --headless --version 2>&1 | tail -1)"
say "godot-g4: run $n in $OUT"

LOG="$OUT/godot.log"
"$GODOT" --path "$HERE" --script res://g4_controller.gd >"$LOG" 2>&1 &
team=$!
start=$(date +%s)
timed_out=0
seen=0
while :; do
	running=1
	kill -0 "$team" 2>/dev/null || running=0
	if [ "$running" = 1 ] && [ $(( $(date +%s) - start )) -ge "$LIMIT" ]; then
		# The watchdog: TERM, then KILL when it is still there 5 s later.
		kill "$team" 2>/dev/null
		sleep 5
		kill -9 "$team" 2>/dev/null
		timed_out=1
	fi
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
[ "$timed_out" = 1 ] && say "godot-g4: timeout, stopped after $LIMIT s"
if [ "$code" != 0 ] && ! grep -q "godot-g4: done" "$LOG"; then
	grep -v "godot-g4:" "$LOG" | tail -n 25 | while IFS= read -r line; do
		say "godot-g4: log $line"
	done
fi
say "godot-g4: exit $code"
