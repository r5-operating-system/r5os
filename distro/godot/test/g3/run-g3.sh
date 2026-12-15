#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G3 in the guest, on the desktop (Godot's headless mode has no sound):
# put the template and this folder in the home and run this script. Every
# "godot-g3:" line also goes to /dev/dprintf, so the host sees it in the
# serial log.
#   GODOT  the template (default: godot.r5.template_debug.x86_64 next to this folder)
#   OUT    where the log goes (default: $TMPDIR/godot-g3)
#   LIMIT  seconds the run may take before it is stopped (default 120)
HERE="$(cd "$(dirname "$0")" && pwd)"
GODOT="${GODOT:-$HERE/../godot.r5.template_debug.x86_64}"
OUT="${OUT:-${TMPDIR:-/tmp}/godot-g3}"
LIMIT="${LIMIT:-120}"
say() { echo "$1"; echo "$1" > /dev/dprintf; }

chmod +x "$GODOT" 2>/dev/null || true
rm -rf "$OUT"
mkdir -p "$OUT"
say "godot-g3: version $("$GODOT" --headless --version 2>&1 | tail -1)"
"$GODOT" --verbose --path "$HERE" --script res://g3_sound.gd >"$OUT/sound.log" 2>&1 &
pid=$!
# A watchdog stops a run that hangs: TERM after LIMIT seconds, KILL 5 later.
( sleep "$LIMIT"; touch "$OUT/timeout"; kill "$pid" 2>/dev/null; sleep 5; kill -9 "$pid" 2>/dev/null ) &
dog=$!
wait "$pid"
code=$?
kill "$dog" 2>/dev/null
grep "godot-g3:\|MediaKit" "$OUT/sound.log" | while IFS= read -r line; do
	say "$line"
done
[ -f "$OUT/timeout" ] && say "godot-g3: timeout FAIL after $LIMIT s"
say "godot-g3: exit $code"
