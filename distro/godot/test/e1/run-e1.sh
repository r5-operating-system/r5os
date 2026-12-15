#!/bin/bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step E1 in the guest (docs/design/GODOT-EDITOR.md): copy scripts/build-godot.sh's
# out folder into the home, then run this script from a Terminal on the
# desktop. Every "godot-e1:" line also goes to /dev/dprintf, so the host
# sees it in the serial log. On the host, in WSL next to QEMU:
#   scripts/godot-g2-drive.py --prefix godot-e1 <serial-log> <qmp-socket> <shot-folder>
# does the pointer, the keys and the screendumps; this script answers the
# rest (hey, trash, Tracker).
#   EDITOR    the editor (default: godot.r5.editor.x86_64 next to this folder)
#   TEMPLATE  the template (default: godot.r5.template_debug.x86_64 next to it)
#   E1_EDITOR=0  skip the editor's own start (part 2)
HERE="$(cd "$(dirname "$0")" && pwd)"
EDITOR="${EDITOR:-$HERE/../godot.r5.editor.x86_64}"
TEMPLATE="${TEMPLATE:-$HERE/../godot.r5.template_debug.x86_64}"
say() { echo "$1"; echo "$1" > /dev/dprintf; }
failed=0
fail() { say "godot-e1: FAIL $1"; failed=1; }

chmod +x "$EDITOR" "$TEMPLATE" 2>/dev/null || true
OUT="${TMPDIR:-/tmp}/godot-e1"
rm -rf "$OUT"
mkdir -p "$OUT"
export E1_ANSWERS="$OUT/answers"
: >"$E1_ANSWERS"
answer() { echo "$1 $2" >>"$E1_ANSWERS"; }

# How many windows the program has: hey -o prints only the number. hey
# finds the program by its file name, as the roster knows it. When hey
# gives no number, its whole answer goes into the log line instead.
hey_count() {
	local reply
	reply=$(hey -o "$1" count Window 2>&1)
	case "$reply" in
		''|*[!0-9]*) echo "none ($(echo "$reply" | tr '\n' ' '))" ;;
		*) echo "$reply" ;;
	esac
}
GAME="$(basename "$TEMPLATE")"
EDITOR_NAME="$(basename "$EDITOR")"

# Part 1: the test game in its own windows. A copy of the project is
# imported first, as an exported game would be: the editor writes
# .godot/global_script_class_cache.cfg, which a template reads at start
# ("Could not load global script cache" without it).
GAME_PROJECT="$OUT/game-project"
cp -r "$HERE/project" "$GAME_PROJECT"
"$EDITOR" --headless --path "$GAME_PROJECT" --import >"$OUT/game-import.log" 2>&1
say "godot-e1: game import exit $?"
LOG="$OUT/game.log"
"$TEMPLATE" --path "$GAME_PROJECT" >"$LOG" 2>&1 &
team=$!
seen=0
start=$(date +%s)
while :; do
	running=1
	kill -0 "$team" 2>/dev/null || running=0
	# A script that does not load never reaches its end.
	if grep -qE "SCRIPT ERROR|Parse Error" "$LOG"; then
		say "godot-e1: script error"
		grep -E "SCRIPT ERROR|Parse Error|at: " "$LOG" | head -10 | while IFS= read -r line; do
			say "godot-e1: game log $line"
		done
		kill "$team" 2>/dev/null
		running=0
	fi
	if [ $(($(date +%s) - start)) -gt 300 ]; then
		say "godot-e1: timeout"
		kill "$team" 2>/dev/null
		running=0
	fi
	total=$(wc -l <"$LOG")
	if [ "$total" -gt "$seen" ]; then
		while IFS= read -r line; do
			say "$line"
			case "$line" in
			*"godot-e1: ask count-windows"*)
				answer windows "$(hey_count "$GAME")"
				;;
			*"godot-e1: ask trash-has "*)
				name="${line#*ask trash-has }"
				if trash --list 2>/dev/null | grep -qF "$name"; then
					answer trash yes
				else
					answer trash no
				fi
				;;
			*"godot-e1: ask close-tracker "*)
				name="${line#*ask close-tracker }"
				hey Tracker quit of Window "$name" >/dev/null 2>&1
				closed=no
				for _ in 1 2 3 4 5 6 7 8 9 10; do
					if ! hey Tracker get Title of Window "$name" 2>/dev/null | grep -qF "$name"; then
						closed=yes
						break
					fi
					sleep 0.5
				done
				answer closed "$closed"
				;;
			*"godot-e1: ask frame "*)
				# hey prints "BRect(600.0, 150.0, 899.0, 349.0)"; older
				# builds label the fields ("BRect(l:600.0, t:150.0, ...)").
				# Both give "600 150".
				name="${line#*ask frame }"
				rect=$(hey "$GAME" get Frame of Window "$name" 2>&1)
				place=$(echo "$rect" | sed -n 's/.*BRect(\(l:\)\{0,1\}\([-0-9]*\)[.0-9]*, *\(t:\)\{0,1\}\([-0-9]*\).*/\2 \4/p')
				answer frame "${place:-none ($(echo "$rect" | tr '\n' ' '))}"
				;;
			*"godot-e1: ask tracker-has "*)
				name="${line#*ask tracker-has }"
				found=no
				for _ in 1 2 3 4 5 6 7 8 9 10; do
					if hey Tracker get Title of Window "$name" 2>/dev/null | grep -qF "$name"; then
						found=yes
						break
					fi
					sleep 1
				done
				answer tracker "$found"
				# Close it again.
				hey Tracker quit of Window "$name" >/dev/null 2>&1
				;;
			esac
		done < <(sed -n "$((seen + 1)),${total}p" "$LOG" | grep "godot-e1:")
		seen=$total
	fi
	[ "$running" = 0 ] && break
	sleep 0.2
done
wait "$team"
code=$?
say "godot-e1: game exit $code"
[ "$code" = 0 ] || fail "game exit $code"
grep -q "godot-e1: done ok" "$LOG" || fail "game"
# Every error, warning and child-process complaint, with the line after
# it (Godot's "at: function (file:line)"), so the host sees them.
grep -E -A1 "ERROR|WARNING|crash|Could not create child process" "$LOG" | grep -v '^--$' | while IFS= read -r line; do
	say "godot-e1: game log $line"
done

# Part 2: the editor itself: the project manager, then the editor on a copy
# of the test project. Each runs 40 s; the host takes a screendump. Each
# must quit with exit 0 and log no ERROR; its ERROR and WARNING lines are
# listed for the report.
if [ "${E1_EDITOR:-1}" = 1 ]; then
	WORK="$OUT/project"
	cp -r "$HERE/project" "$WORK"
	for part in manager editor; do
		if [ "$part" = manager ]; then
			"$EDITOR" --project-manager >"$OUT/$part.log" 2>&1 &
		else
			"$EDITOR" -e --path "$WORK" >"$OUT/$part.log" 2>&1 &
		fi
		team=$!
		sleep 40
		if kill -0 "$team" 2>/dev/null; then
			say "godot-e1: $part running windows $(hey_count "$EDITOR_NAME")"
			say "godot-e1: ask shot e1-$part"
			sleep 3
			hey "$EDITOR_NAME" quit >/dev/null 2>&1
			for _ in 1 2 3 4 5 6 7 8 9 10; do
				kill -0 "$team" 2>/dev/null || break
				sleep 1
			done
			kill "$team" 2>/dev/null
		else
			fail "$part stopped by itself"
		fi
		wait "$team"
		code=$?
		say "godot-e1: $part exit $code"
		[ "$code" = 0 ] || fail "$part exit $code"
		errors=$(grep -c "ERROR" "$OUT/$part.log")
		say "godot-e1: $part errors $errors warnings $(grep -c "WARNING" "$OUT/$part.log")"
		[ "$errors" = 0 ] || fail "$part errors $errors"
		grep -E -A1 "ERROR|WARNING|crash|signal" "$OUT/$part.log" | grep -v '^--$' | while IFS= read -r line; do
			say "godot-e1: $part log $line"
		done
	done
fi

if [ "$failed" = 0 ]; then
	say "godot-e1: done ok"
else
	say "godot-e1: done failed"
fi
say "godot-e1: ask done"
exit "$failed"
