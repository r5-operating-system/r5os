#!/bin/bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step E2 in the guest (docs/design/GODOT-EDITOR.md): Play in the editor, the
# debugger, Stop, twice. Copy scripts/build-godot.sh's out folder into the
# home, then run this script from a Terminal on the desktop. It opens the
# editor on a copy of the test project; the plug-in in project/addons/e2
# drives the editor and prints "godot-e2:" lines. Every one also goes to
# /dev/dprintf, so the host sees it in the serial log. On the host, in WSL
# next to QEMU:
#   scripts/godot-g2-drive.py --prefix godot-e2 <serial-log> <qmp-socket> <shot-folder>
# presses F5 and takes the screendumps; this script answers the rest (how
# many programs).
#   EDITOR    the editor (default: godot.r5.editor.x86_64 next to this folder)
HERE="$(cd "$(dirname "$0")" && pwd)"
EDITOR="${EDITOR:-$HERE/../godot.r5.editor.x86_64}"
say() { echo "$1"; echo "$1" > /dev/dprintf; }
failed=0
fail() { say "godot-e2: FAIL $1"; failed=1; }

chmod +x "$EDITOR" 2>/dev/null || true
OUT="${TMPDIR:-/tmp}/godot-e2"
rm -rf "$OUT"
mkdir -p "$OUT"
export E2_ANSWERS="$OUT/answers"
: >"$E2_ANSWERS"
answer() { echo "$1 $2" >>"$E2_ANSWERS"; }
EDITOR_NAME="$(basename "$EDITOR")"

# The game is the editor's own binary, started again (OS::create_instance()):
# count the programs with that name in ps.
teams() {
	ps 2>/dev/null | grep -cF "$EDITOR_NAME"
}

WORK="$OUT/project"
cp -r "$HERE/project" "$WORK"
LOG="$OUT/editor.log"
"$EDITOR" -e --path "$WORK" >"$LOG" 2>&1 &
team=$!
seen=0
start=$(date +%s)
done_asked=0
while :; do
	running=1
	kill -0 "$team" 2>/dev/null || running=0
	if [ $(($(date +%s) - start)) -gt 420 ]; then
		fail "timeout"
		break
	fi
	total=$(wc -l <"$LOG")
	if [ "$total" -gt "$seen" ]; then
		while IFS= read -r line; do
			case "$line" in
			*"godot-e2"*|*"SCRIPT ERROR"*|*"Parse Error"*) say "$line" ;;
			esac
			case "$line" in
			*"godot-e2: ask teams "*)
				run="${line#*ask teams }"
				answer "teams$run" "$(teams)"
				;;
			*"godot-e2: ask gone "*)
				# "gone <run> <pid>": the game's team ends, and only the
				# editor is left in ps.
				set -- ${line#*ask gone }
				gone=no
				for _ in 1 2 3 4 5 6 7 8 9 10; do
					if ! kill -0 "$2" 2>/dev/null; then
						gone=yes
						break
					fi
					sleep 0.5
				done
				answer "gone$1" "$gone $(teams)"
				;;
			*"godot-e2: finished"*)
				done_asked=1
				;;
			esac
		done < <(sed -n "$((seen + 1)),${total}p" "$LOG")
		seen=$total
	fi
	[ "$done_asked" = 1 ] && break
	[ "$running" = 0 ] && break
	sleep 1
done
grep -q "godot-e2: done ok" "$LOG" || fail "the plug-in did not end with done ok"

# The editor quits as a person would quit it; it must end with exit 0.
if kill -0 "$team" 2>/dev/null; then
	hey "$EDITOR_NAME" quit >/dev/null 2>&1
	for _ in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do
		kill -0 "$team" 2>/dev/null || break
		sleep 1
	done
	kill "$team" 2>/dev/null
else
	fail "editor stopped by itself"
fi
wait "$team"
code=$?
say "godot-e2: editor exit $code"
[ "$code" = 0 ] || fail "editor exit $code"
say "godot-e2: programs left $(teams)"
[ "$(teams)" = 0 ] || fail "programs left $(teams)"
errors=$(grep -c "ERROR" "$LOG")
say "godot-e2: editor errors $errors warnings $(grep -c "WARNING" "$LOG")"
[ "$errors" = 0 ] || fail "editor errors $errors"
grep -E -A1 "ERROR|WARNING|crash|signal|Could not create child process" "$LOG" | grep -v '^--$' | while IFS= read -r line; do
	say "godot-e2: editor log $line"
done

if [ "$failed" = 0 ]; then
	say "godot-e2: script done ok"
else
	say "godot-e2: script done failed"
fi
say "godot-e2: ask done"
exit "$failed"
