#!/bin/bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step E4, engine part (docs/design/GODOT-EDITOR.md), in the guest, after
# the package godot_templates is installed: both templates are there, run
# a game's pack, the debug one as a debug build and the release one as a
# release build, and refuse --path. Run it in a Terminal of the signed-in account:
#   ~/godot/e4/run-e4.sh
# Every line starts with "godot-e4:" and also goes to /dev/dprintf; a good
# run ends with "godot-e4: done ok".
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
failed=0
say() {
	echo "godot-e4: $*"
	echo "godot-e4: $*" >/dev/dprintf 2>/dev/null
}
ok() { say "ok $*"; }
fail() { say "FAIL $*"; failed=1; }

# limited <seconds> <command...>: the command in the background, killed
# when it runs longer; exit 124 then.
limited() {
	local seconds="$1"
	shift
	"$@" &
	local pid=$! tenths=0
	while kill -0 "$pid" 2>/dev/null; do
		if [ "$tenths" -ge $((seconds * 10)) ]; then
			kill -KILL "$pid" 2>/dev/null
			wait "$pid" 2>/dev/null
			return 124
		fi
		sleep 0.1
		tenths=$((tenths + 1))
	done
	wait "$pid"
}

FOLDER="$(ls -d /boot/system/data/godot/export_templates/*/ 2>/dev/null | head -1)"
[ -n "$FOLDER" ] || { fail "no /boot/system/data/godot/export_templates/<version>"; say "done FAIL"; exit 1; }
ok "folder $FOLDER"
for path in /boot/system/documentation/packages/godot_templates/LICENSE.txt \
		/boot/system/documentation/packages/godot_templates/COPYRIGHT.txt; do
	if [ -f "$path" ]; then ok "file $path"; else fail "file $path"; fi
done

# A game as an export makes it: the template with the game's pack next to
# it (e4.pck, from export-e4.sh on the host). A copy in the home, not
# /tmp (#5541).
PCK="$HERE/e4.pck"
[ -s "$PCK" ] || { fail "no $PCK: run export-e4.sh on the host"; say "done FAIL"; exit 1; }
WORK="$(mktemp -d "$HOME/godot-e4-XXXXXX")" || { fail "no folder in $HOME"; exit 1; }
for kind in debug release; do
	template="${FOLDER}r5_$kind.x86_64"
	if [ ! -x "$template" ]; then
		fail "template $template"
		continue
	fi
	game="$WORK/e4-$kind"
	cp "$template" "$game" && cp "$PCK" "$game.pck" || { fail "copy the $kind game"; continue; }
	limited 60 "$game" >"$WORK/$kind.log" 2>&1
	status=$?
	want=true
	[ "$kind" = release ] && want=false
	if grep -q "godot-e4-game: hello debug $want" "$WORK/$kind.log"; then
		ok "$kind template runs its pack (exit $status)"
	else
		fail "$kind template: exit $status"
		tail -20 "$WORK/$kind.log" | sed 's/^/godot-e4: log: /'
	fi
	# Built with Godot's default disable_path_overrides=yes: a game does not
	# run another project given with --path.
	mkdir -p "$WORK/other" && cp -r "$HERE/project/." "$WORK/other/"
	limited 60 "$game" --path "$WORK/other" >"$WORK/$kind-path.log" 2>&1
	if grep -q "without support for path overrides" "$WORK/$kind-path.log" \
			&& ! grep -q "godot-e4-game: hello" "$WORK/$kind-path.log"; then
		ok "$kind template refuses --path"
	else
		fail "$kind template took --path"
		tail -10 "$WORK/$kind-path.log" | sed 's/^/godot-e4: log: /'
	fi
done

if [ "$failed" = 0 ]; then
	cd "$HOME" && rm -rf "$WORK"
	say "done ok"
else
	say "kept $WORK"
	say "done FAIL"
fi
exit "$failed"
