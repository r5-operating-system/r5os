#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G2 in the guest, on the desktop: put the template and this folder in
# the home and run this script (a Terminal, or a boot script). Every
# "godot-g2:" line goes to /dev/dprintf as soon as Godot prints it, so the
# host sees it in the serial log; scripts/godot-g2-drive.py on the host
# answers the "ask" lines for keys, mouse and screendumps. This script
# answers the ones for the clipboard (the clipboard tool) and the input
# method (hey, to the Godot view).
#   GODOT  the template (default: godot.r5.template_debug.x86_64 next to this folder)
#   OUT    where the log goes (default: $TMPDIR/godot-g2)
#   GODOT_ARGS  more arguments for Godot, e.g. the OpenGL renderer (step G5:
#          --rendering-method gl_compatibility --rendering-driver opengl3)
HERE="$(cd "$(dirname "$0")" && pwd)"
GODOT="${GODOT:-$HERE/../godot.r5.template_debug.x86_64}"
OUT="${OUT:-${TMPDIR:-/tmp}/godot-g2}"
GODOT_ARGS="${GODOT_ARGS:-}"
say() { echo "$1"; echo "$1" > /dev/dprintf; }

chmod +x "$GODOT" 2>/dev/null || true
rm -rf "$OUT"
mkdir -p "$OUT"
LOG="$OUT/input.log"
say "godot-g2: version $("$GODOT" --headless --version 2>&1 | tail -1)"

"$GODOT" $GODOT_ARGS --path "$HERE" --script res://g2_input.gd >"$LOG" 2>&1 &
team=$!
say "godot-g2: team $team"

# An input method event goes to the Godot view as B_INPUT_METHOD_EVENT
# ('IMEV') with the fields BTextView reads: be:opcode 0 started, 2 changed,
# 1 stopped; be:string, be:confirmed.
seen=0
start=$(date +%s)
while :; do
	running=1
	kill -0 "$team" 2>/dev/null || running=0
	grep -q "godot-g2: ask done" "$LOG" && running=0
	if [ $(($(date +%s) - start)) -gt 600 ]; then
		say "godot-g2: timeout"
		kill "$team" 2>/dev/null
		running=0
	fi
	total=$(wc -l <"$LOG")
	if [ "$total" -gt "$seen" ]; then
		sed -n "$((seen + 1)),${total}p" "$LOG" | grep "godot-g2:" | while IFS= read -r line; do
			say "$line"
			case "$line" in
			*"godot-g2: ask clip-read "*)
				want="${line#*ask clip-read }"
				got="$(clipboard -p 2>&1)"
				if [ "$got" = "$want" ]; then
					say "godot-g2: clipboard out ok"
				else
					say "godot-g2: clipboard out FAIL '$got'"
				fi
				;;
			*"godot-g2: ask clip-write "*)
				clipboard -c "${line#*ask clip-write }"
				;;
			*"godot-g2: ask ime-preedit "*)
				text="${line#*ask ime-preedit }"
				hey "$team" 'IMEV' of View 0 of Window 0 with "be:opcode=int32(0)" >/dev/null 2>&1
				hey "$team" 'IMEV' of View 0 of Window 0 with "be:opcode=int32(2)" and "be:string=$text" >/dev/null 2>&1
				say "godot-g2: hey ime preedit sent"
				;;
			*"godot-g2: ask ime-commit "*)
				text="${line#*ask ime-commit }"
				hey "$team" 'IMEV' of View 0 of Window 0 with "be:opcode=int32(2)" and "be:string=$text" and "be:confirmed=bool(true)" >/dev/null 2>&1
				hey "$team" 'IMEV' of View 0 of Window 0 with "be:opcode=int32(1)" >/dev/null 2>&1
				say "godot-g2: hey ime commit sent"
				;;
			esac
		done
		seen=$total
	fi
	[ "$running" = 0 ] && break
	sleep 0.2
done
wait "$team"
code=$?
say "godot-g2: exit $code"
