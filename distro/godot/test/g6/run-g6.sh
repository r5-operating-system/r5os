#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G6 in the guest, on the desktop: R5's template runs "Platformer 3D",
# exported on Linux by scripts/godot-g6-export.sh, with --main-pack. Put
# the template and this folder (with platformer.pck)
# in the home and run this script; scripts/godot-g2-drive.py --prefix
# godot-g6 on the host answers the "ask" lines (keys and screendumps).
# Every "godot-g6:" line goes to /dev/dprintf, so the host sees it.
#   GODOT  the template (default: godot.r5.template_debug.x86_64 next to this folder)
#   OUT    where the log goes (default: $TMPDIR/godot-g6)
HERE="$(cd "$(dirname "$0")" && pwd)"
GODOT="${GODOT:-$HERE/../godot.r5.template_debug.x86_64}"
OUT="${OUT:-${TMPDIR:-/tmp}/godot-g6}"
PCK="$HERE/platformer.pck"
say() { echo "$1"; echo "$1" > /dev/dprintf; }

chmod +x "$GODOT" 2>/dev/null || true
rm -rf "$OUT"
mkdir -p "$OUT"
LOG="$OUT/game.log"
say "godot-g6: version $("$GODOT" --headless --version 2>&1 | tail -1)"
if [ ! -s "$PCK" ]; then
	say "godot-g6: done FAIL no $PCK (scripts/godot-g6-export.sh)"
	exit 1
fi

# Godot reads override.cfg next to a --main-pack
# (ProjectSettings::_setup()): the watcher becomes an autoload of the game.
cat >"$HERE/override.cfg" <<OVERRIDE
[application]

run/flush_stdout_on_print=true

[autoload]

G6Watch="*$HERE/g6_watch.gd"
OVERRIDE

"$GODOT" --main-pack "$PCK" >"$LOG" 2>&1 &
team=$!
say "godot-g6: team $team"

seen=0
start=$(date +%s)
while :; do
	running=1
	kill -0 "$team" 2>/dev/null || running=0
	if [ $(($(date +%s) - start)) -gt 300 ]; then
		say "godot-g6: timeout"
		kill "$team" 2>/dev/null
		running=0
	fi
	total=$(wc -l <"$LOG")
	if [ "$total" -gt "$seen" ]; then
		sed -n "$((seen + 1)),${total}p" "$LOG" | grep "godot-g6:" | while IFS= read -r line; do
			say "$line"
		done
		seen=$total
	fi
	[ "$running" = 0 ] && break
	sleep 0.2
done
wait "$team"
code=$?
rm -f "$HERE/override.cfg"
if [ "$code" != 0 ]; then
	# Godot's own errors, when the game did not end the way the watcher ends it.
	grep -v "godot-g6:" "$LOG" | tail -n 25 | while IFS= read -r line; do
		say "godot-g6: log $line"
	done
fi
say "godot-g6: exit $code"
