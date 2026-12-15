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
# count the programs with that file name in ps. Haiku's ps prints a team's
# whole command line (team_info.args) and then four numbers (id, threads,
# gid, uid). The numbers are cut off; what is left must be the program
# file, ending in "/<name>", alone or followed by a space and its
# arguments, so a folder with a space in its name still matches. The name
# goes to awk in the environment: in its arguments awk (like grep) would
# match itself.
editor_teams() {
	ps 2>/dev/null | E2_NAME="$EDITOR_NAME" awk '
		{
			args = $0
			sub(/[ \t]+-?[0-9]+[ \t]+[0-9]+[ \t]+[0-9]+[ \t]+[0-9]+[ \t]*$/, "", args)
			key = "/" ENVIRON["E2_NAME"]
			at = index(args, key)
			if (at == 0) next
			after = substr(args, at + length(key), 1)
			if (after == "" || after == " ") print
		}'
}
teams() {
	editor_teams | wc -l | tr -d ' '
}
# Every such program with its id and whole command line, for the log.
log_teams() {
	editor_teams | while IFS= read -r t; do
		say "godot-e2: ps $1 $t"
	done
}

# The areas of a team (listarea): the total, and every area of 8 MiB or
# more, biggest first, in MiB: size, in RAM, name. listarea's last seven
# columns are size, alloc., #-cow, #-in, #-out, lock, prot (hex for the
# first two); the name, which may have spaces, comes before the address.
# Thread stacks (names ending in _stack) do not count against the commit
# limit (Haiku's vm.cpp: a stack may overcommit).
memory_report() {
	local who="$1" team_id="$2"
	listarea "$team_id" 2>/dev/null | awk -v who="$who" '
		function hex(s,   i, v) {
			v = 0; s = tolower(s); sub(/^0x/, "", s)
			for (i = 1; i <= length(s); i++)
				v = v * 16 + index("0123456789abcdef", substr(s, i, 1)) - 1
			return v
		}
		NF >= 10 && $1 ~ /^[0-9]+$/ {
			size = hex($(NF - 6)); ram = hex($(NF - 5))
			name = $2
			for (i = 3; i <= NF - 8; i++) name = name " " $i
			total += size; in_ram += ram; n++
			if (name ~ /_stack$/) stacks += size
			if (size >= 8 * 1048576)
				printf "%d godot-e2: memory %s area %d MiB (%d MiB in RAM) %s\n", size, who, size / 1048576, ram / 1048576, name
		}
		END {
			printf "999999999999 godot-e2: memory %s total %d MiB in %d areas, %d MiB in RAM, stacks %d MiB\n", who, total / 1048576, n, in_ram / 1048576, stacks / 1048576
		}' | sort -rn | cut -d' ' -f2- | head -26
	listarea 2>/dev/null | head -1 | sed "s/^/godot-e2: memory $who system /"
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
			*"godot-e2: ask memory "*)
				# "memory <tag> <team>": the editor (tag editor) or the game.
				set -- ${line#*ask memory }
				memory_report "$1" "$2" | while IFS= read -r m; do say "$m"; done
				answer "memory$1" done
				;;
			*"godot-e2: ask teams "*)
				run="${line#*ask teams }"
				log_teams "run $run"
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
				log_teams "after stop $1"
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
log_teams "at the end"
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
