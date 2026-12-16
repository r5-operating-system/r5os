#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G1 in the guest, on the desktop: put the template and this folder in
# the home, then run this script from a Terminal. Every "godot-g1:" line
# also goes to /dev/dprintf, so the host sees it in the serial log.
#   GODOT  the template (default: godot.r5.template_debug.x86_64 next to this folder)
#   OUT    where frames and logs go (default: $TMPDIR/godot-g1)
#   GODOT_ARGS  more arguments for the windowed runs, e.g. the OpenGL renderer
#          (step G5: --rendering-method gl_compatibility --rendering-driver opengl3)
#   LIMIT  seconds one Godot run may take before it is stopped (default 120);
#          a stopped run prints "godot-g1: <run> timeout FAIL"
# The frames (g1_2d*.png, g1_3d*.png) stay in OUT for a look by eye.
HERE="$(cd "$(dirname "$0")" && pwd)"
GODOT="${GODOT:-$HERE/../godot.r5.template_debug.x86_64}"
OUT="${OUT:-${TMPDIR:-/tmp}/godot-g1}"
GODOT_ARGS="${GODOT_ARGS:-}"
LIMIT="${LIMIT:-120}"
say() { echo "$1"; echo "$1" > /dev/dprintf; }
# stop <pid>: TERM, then KILL when it is still there 5 seconds later.
stop() {
	kill "$1" 2>/dev/null
	n=0
	while [ $n -lt 5 ] && kill -0 "$1" 2>/dev/null; do
		sleep 1
		n=$((n + 1))
	done
	kill -9 "$1" 2>/dev/null
}
# limited <run> <command...>: runs the command for at most LIMIT seconds.
# A watchdog stops it after that and leaves a mark, so the timeout is told
# apart from an ordinary exit code.
limited() {
	mark="$OUT/timeout-$1"
	shift
	rm -f "$mark"
	"$@" &
	pid=$!
	( sleep "$LIMIT"; touch "$mark"; stop "$pid" ) &
	dog=$!
	wait "$pid"
	code=$?
	kill "$dog" 2>/dev/null
	return $code
}
timed_out() {
	if [ -f "$OUT/timeout-$1" ]; then
		say "godot-g1: $1 timeout FAIL after $LIMIT s"
	fi
}
pass() {
	# The godot-g1 lines of a log, to the screen and the serial log.
	grep "godot-g1:" "$1" | while IFS= read -r line; do
		say "$line"
	done
}
last_frame() {
	ls "$OUT"/"$1"[0-9]*.png 2>/dev/null | tail -1
}

chmod +x "$GODOT" 2>/dev/null || true
rm -rf "$OUT"
mkdir -p "$OUT"
say "godot-g1: version $("$GODOT" --headless --version 2>&1 | tail -1)"

# 1. 2D and 3D, 30 frames each at a fixed 30 fps, written as PNG frames.
for kind in 2d 3d; do
	points=""
	[ "$kind" = 3d ] && points="--points $OUT/g1_3d.json"
	limited "$kind" "$GODOT" $GODOT_ARGS --path "$HERE" --script "res://g1_$kind.gd" \
		--write-movie "$OUT/g1_$kind.png" --fixed-fps 30 --quit-after 30 \
		-- $points >"$OUT/$kind.log" 2>&1
	code=$?
	pass "$OUT/$kind.log"
	timed_out "$kind"
	say "godot-g1: $kind exit $code frames $(ls "$OUT"/g1_"$kind"[0-9]*.png 2>/dev/null | wc -l)"
	frame="$(last_frame "g1_$kind")"
	if [ -z "$frame" ]; then
		say "godot-g1: check $kind done FAIL no frames"
		continue
	fi
	if [ "$kind" = 3d ]; then
		limited "check-$kind" "$GODOT" --headless --path "$HERE" --script res://g1_check.gd -- 3d "$frame" "$OUT/g1_3d.json" >"$OUT/check-$kind.log" 2>&1
	else
		limited "check-$kind" "$GODOT" --headless --path "$HERE" --script res://g1_check.gd -- 2d "$frame" >"$OUT/check-$kind.log" 2>&1
	fi
	pass "$OUT/check-$kind.log"
	timed_out "check-$kind"
done

# 2. The window: the game's own calls first, then from outside with hey,
# the way the Deskbar and the window's buttons do it.
"$GODOT" $GODOT_ARGS --path "$HERE" --script res://g1_window.gd >"$OUT/window.log" 2>&1 &
team=$!
say "godot-g1: window team $team"
n=0
while [ $n -lt 60 ] && ! grep -q "godot-g1: window api done" "$OUT/window.log"; do
	sleep 1
	n=$((n + 1))
done
say "godot-g1: hey title $(hey "$team" get Title of Window 0 2>&1 | tr '\n' ' ')"
hey "$team" set Frame of Window 0 to "BRect(100,100,739,459)" >/dev/null 2>&1
sleep 2
say "godot-g1: hey resized"
hey "$team" set Minimize of Window 0 to true >/dev/null 2>&1
sleep 2
hey "$team" set Minimize of Window 0 to false >/dev/null 2>&1
sleep 2
say "godot-g1: hey minimized and restored"
# Workspace 2 (bit 1), then back to workspace 1 (bit 0).
hey "$team" set Workspaces of Window 0 to 2 >/dev/null 2>&1
sleep 2
hey "$team" set Workspaces of Window 0 to 1 >/dev/null 2>&1
sleep 2
say "godot-g1: hey workspace 2 and back"
# Quit from outside: the same request as the close button.
hey "$team" quit >/dev/null 2>&1
# The quit must end the program within 30 seconds; otherwise it is stopped.
n=0
while [ $n -lt 30 ] && kill -0 "$team" 2>/dev/null; do
	sleep 1
	n=$((n + 1))
done
if kill -0 "$team" 2>/dev/null; then
	stop "$team"
	touch "$OUT/timeout-window"
fi
wait "$team"
code=$?
pass "$OUT/window.log"
if [ -f "$OUT/timeout-window" ]; then
	say "godot-g1: window timeout FAIL, still running 30 s after the quit"
fi
say "godot-g1: window exit $code"
