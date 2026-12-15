#!/bin/bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step E0 in the guest (docs/design/GODOT-EDITOR.md): copy scripts/build-godot.sh's
# out folder into the home, then run this script from a Terminal on the
# desktop. Every "godot-e0:" line also goes to /dev/dprintf, so the host
# sees it in the serial log.
#   EDITOR    the editor (default: godot.r5.editor.x86_64 next to this folder)
#   TEMPLATE  the template (default: godot.r5.template_debug.x86_64 next to it)
#   E0_FOCUS=0  skip the focus test (it needs the desktop)
HERE="$(cd "$(dirname "$0")" && pwd)"
EDITOR="${EDITOR:-$HERE/../godot.r5.editor.x86_64}"
TEMPLATE="${TEMPLATE:-$HERE/../godot.r5.template_debug.x86_64}"
say() { echo "$1"; echo "$1" > /dev/dprintf; }
# The "godot-e0:" lines of a log, to the serial log as well.
relay() {
	grep "godot-e0:" "$1" | while IFS= read -r line; do
		echo "$line" > /dev/dprintf
	done
}
failed=0
fail() { say "godot-e0: FAIL $1"; failed=1; }

chmod +x "$EDITOR" "$TEMPLATE" 2>/dev/null || true
say "godot-e0: editor version $("$EDITOR" --headless --version 2>&1 | tail -1)"
say "godot-e0: editor size $(stat -c %s "$EDITOR" 2>/dev/null)"

# A copy, so the import does not write into the folder that came with the test.
WORK="${TMPDIR:-/tmp}/godot-e0"
rm -rf "$WORK"
cp -r "$HERE/project" "$WORK"
LOG="${TMPDIR:-/tmp}/godot-e0"

# 1. Import, headless.
start=$(date +%s)
"$EDITOR" --headless --path "$WORK" --import >"$LOG-import.log" 2>&1
code=$?
say "godot-e0: import exit $code in $(( $(date +%s) - start )) s"
[ "$code" = 0 ] || fail "import exit $code"
for pair in "texture.png:ctex" "icon.svg:ctex" "model.gltf:scn" "beep.wav:sample"; do
	file="${pair%%:*}"
	ext="${pair##*:}"
	found=$(ls "$WORK/.godot/imported/$file"-*."$ext" 2>/dev/null | head -1)
	if [ -n "$found" ]; then
		say "godot-e0: imported $file $(basename "$found") $(stat -c %s "$found") bytes"
	else
		fail "imported $file: no .godot/imported/$file-*.$ext"
	fi
done
grep -iE "error|crash" "$LOG-import.log" | head -20

# 2. Export a pack, headless (a pack needs no export template).
"$EDITOR" --headless --path "$WORK" --export-pack "Linux" "$WORK/e0.pck" >"$LOG-export.log" 2>&1
code=$?
say "godot-e0: export-pack exit $code size $(stat -c %s "$WORK/e0.pck" 2>/dev/null)"
[ "$code" = 0 ] && [ -s "$WORK/e0.pck" ] || fail "export-pack"
grep -iE "error|crash" "$LOG-export.log" | head -20

# 3. The template runs the pack: main.gd loads the four files and checks them.
"$TEMPLATE" --headless --main-pack "$WORK/e0.pck" >"$LOG-run.log" 2>&1
code=$?
cat "$LOG-run.log"
relay "$LOG-run.log"
say "godot-e0: run exit $code"
grep -q "godot-e0: run done ok" "$LOG-run.log" || fail "run"

# Waits up to $2 seconds for a line with "$3" in log $1 and prints the
# number after "pid" in it: the team id the game itself reports (getpid()).
# Godot can take long to start in QEMU, and the shell's $! is only printed
# next to it, for the report.
wait_pid() {
	local waited=0
	while [ "$waited" -lt "$2" ]; do
		line=$(grep -m1 "$3" "$1" 2>/dev/null)
		if [ -n "$line" ]; then
			echo "$line" | sed -n 's/.*pid \([0-9][0-9]*\).*/\1/p'
			return 0
		fi
		sleep 1
		waited=$((waited + 1))
	done
	return 1
}

# 4. Thread stacks: a Godot Thread gets 1 MiB (2 MiB in a build without
# optimisation); Haiku's default is 256 KiB. Its stack area is named
# "<thread>_<id>_stack" and is a little larger (guard and TLS). The main
# thread (id = team id) is left out. listarea is read while the thread runs
# (main.gd keeps it alive 8 s after it prints "threads started").
# A new pthread is named "<program file> pthread" (libroot's
# pthread_create()), and the area name is cut at 31 characters: with
# "godot.r5.template_debug.x86_64" the "_stack" falls off. So this step
# runs a copy of the template with a short name.
SHORT="$WORK/e0game"
cp "$TEMPLATE" "$SHORT"
chmod +x "$SHORT"
"$SHORT" --headless --main-pack "$WORK/e0.pck" -- --e0-threads >"$LOG-threads.log" 2>&1 &
shell_pid=$!
team=$(wait_pid "$LOG-threads.log" 60 "godot-e0: threads started")
say "godot-e0: threads team ${team:-none} (shell \$! $shell_pid)"
big=0
small=0
if [ -n "$team" ]; then
	listarea "$team" >"$LOG-areas.txt" 2>&1
	while IFS= read -r line; do
		case "$line" in
			*"_${team}_stack"*|*_kstack*) continue ;;
			*_stack*) ;;
			*) continue ;;
		esac
		# Size is the 7th field from the end (listarea prints it in hex), as
		# thread names may hold spaces.
		size_hex=$(echo "$line" | awk '{ print $(NF-6) }')
		size=$((16#$size_hex))
		name=$(echo "$line" | awk '{ $1=""; NF-=7; sub(/^ /, ""); print }')
		say "godot-e0: stack $name $((size / 1024)) KiB"
		if [ "$size" -ge 1048576 ]; then
			big=$((big + 1))
		else
			small=$((small + 1))
		fi
	done <"$LOG-areas.txt"
	# For the report: how much listarea printed, and every line with
	# "stack" in it (also the main thread's and any the case above skips).
	say "godot-e0: listarea $(wc -l <"$LOG-areas.txt") lines, $(grep -c stack "$LOG-areas.txt") with stack"
	grep stack "$LOG-areas.txt" | while IFS= read -r line; do
		say "godot-e0: listarea $line"
	done
	# The game's threads, from the kernel's side (name, id, state).
	ps -a e0game 2>/dev/null | while IFS= read -r line; do
		say "godot-e0: thread $line"
	done
fi
wait "$shell_pid"
relay "$LOG-threads.log"
say "godot-e0: stacks 1 MiB or more $big, smaller $small"
[ "$big" -ge 1 ] || fail "no thread stack of 1 MiB or more"

# 5. Focus: the game in a window gets the focus, StyledEdit takes it (a new
# window becomes the active one), then hey makes the game's window active
# while StyledEdit is still open. Godot must see
# NOTIFICATION_APPLICATION_FOCUS_OUT and then _IN. The log is read before
# StyledEdit quits, so the focus in comes from hey, not from StyledEdit
# going away.
# hey finds the game by its file name, so it does not depend on which
# window started this script.
if [ "${E0_FOCUS:-1}" = 1 ]; then
	GAME="$(basename "$TEMPLATE")"
	# Every window of the game that hey can reach; a hidden one ignores it.
	activate_game() {
		local count
		count=$(hey -o "$GAME" count Window 2>/dev/null)
		say "godot-e0: game windows ${count:-none}"
		for i in $(seq 0 $(( ${count:-1} - 1 ))); do
			say "godot-e0: hey window $i $(hey "$GAME" get Title of Window "$i" 2>&1 | grep -o '"result".*') $(hey "$GAME" set Active of Window "$i" to true 2>&1 | tr '\n' ' ')"
		done
	}
	"$TEMPLATE" --main-pack "$WORK/e0.pck" -- --e0-focus >"$LOG-focus.log" 2>&1 &
	shell_pid=$!
	team=$(wait_pid "$LOG-focus.log" 60 "godot-e0: focus ready")
	say "godot-e0: focus team ${team:-none} (shell \$! $shell_pid)"
	sleep 2
	activate_game
	sleep 2
	"$(finddir B_SYSTEM_APPS_DIRECTORY)/StyledEdit" >/dev/null 2>&1 &
	sleep 4
	activate_game
	sleep 2
	cp "$LOG-focus.log" "$LOG-focus-hey.log"
	hey StyledEdit quit >/dev/null 2>&1
	hey "$GAME" quit >/dev/null 2>&1
	wait "$shell_pid"
	cat "$LOG-focus.log"
	relay "$LOG-focus.log"
	grep -q "godot-e0: focus out" "$LOG-focus-hey.log" || fail "no focus out"
	# A focus in after the focus out, while StyledEdit was still open.
	sed -n '/godot-e0: focus out/,$p' "$LOG-focus-hey.log" | grep -q "godot-e0: focus in" || fail "no focus in from hey after the focus out"
fi

if [ "$failed" = 0 ]; then
	say "godot-e0: done ok"
else
	say "godot-e0: done failed"
fi
exit "$failed"
