#!/bin/bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step E4 (docs/design/GODOT-EDITOR.md), in the guest, after the packages
# godot and godot_templates are installed: the installed files, the type of
# project.godot, an export with the packaged templates (debug and release)
# and the exported games, and project.godot opened the way Tracker opens
# it. Run it in a Terminal of the signed-in account:
#   ~/godot/e4/run-e4.sh
# Every line starts with "godot-e4:" and also goes to /dev/dprintf; a good
# run ends with "godot-e4: done ok".
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
APP=/boot/system/apps/Godot/Godot
SIGNATURE=application/x-vnd.godot
failed=0
say() {
	echo "godot-e4: $*"
	echo "godot-e4: $*" >/dev/dprintf 2>/dev/null
}
ok() { say "ok $*"; }
fail() { say "FAIL $*"; failed=1; }

# limited <seconds> <command...>: the command in the background, killed
# when it runs longer; exit 124 then (as E3's helper: timeout(1) did not
# return there).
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

# 1. The installed files.
for path in "$APP" /boot/system/data/deskbar/menu/Applications/Godot \
		/boot/system/data/mime_db/application/x-godot-project \
		/boot/system/documentation/packages/godot/LICENSE.txt \
		/boot/system/documentation/packages/godot/COPYRIGHT.txt \
		/boot/system/documentation/packages/godot_templates/COPYRIGHT.txt; do
	if [ -e "$path" ]; then ok "file $path"; else fail "file $path"; fi
done
TEMPLATES="$(ls -d /boot/system/data/godot/export_templates/*/ 2>/dev/null | head -1)"
for file in r5_debug.x86_64 r5_release.x86_64; do
	if [ -n "$TEMPLATES" ] && [ -f "$TEMPLATES/$file" ]; then
		ok "template $TEMPLATES$file"
	else
		fail "template $file in /boot/system/data/godot/export_templates"
	fi
done
signature="$(catattr BEOS:APP_SIG "$APP" 2>&1)"
case "$signature" in
	*"$SIGNATURE"*) ok "signature $SIGNATURE" ;;
	*) fail "signature: $signature" ;;
esac
# The person's own templates would be found too; the export below must use
# the packaged ones.
own="$(finddir B_USER_DATA_DIRECTORY 2>/dev/null)/godot/export_templates"
if ls "$own"/*/r5_*.x86_64 >/dev/null 2>&1; then
	say "note: templates in $own as well; move them away so the test uses the package"
fi

# A folder of its own in the home (not /tmp, #5541).
WORK="$(mktemp -d "$HOME/godot-e4-XXXXXX")" || { fail "no folder in $HOME"; exit 1; }
cp -r "$HERE/project/." "$WORK/" && cp "$HERE/export_presets.cfg" "$WORK/export_presets.cfg" \
	|| { fail "copy the project to $WORK"; exit 1; }

# 2. The type of project.godot: by the registrar's rules (the sniff rule of
# the package's MIME type), as Tracker sets it.
mimeset -f "$WORK/project.godot" >/dev/null 2>&1
type="$(catattr BEOS:TYPE "$WORK/project.godot" 2>&1)"
case "$type" in
	*application/x-godot-project*) ok "type of project.godot" ;;
	*) fail "type of project.godot: $type" ;;
esac

# 3. Export with the packaged templates (the preset names none).
cd "$WORK" || exit 1
limited 300 "$APP" --headless --path "$WORK" --import >"$WORK/import.log" 2>&1
say "import exit $?"
for kind in debug release; do
	out="$WORK/e4-$kind.hpkg"
	limited 300 "$APP" --headless --path "$WORK" "--export-$kind" "R5" "$out" >"$WORK/export-$kind.log" 2>&1
	status=$?
	if [ "$status" = 0 ] && [ -s "$out" ]; then
		ok "export $kind ($(stat -c %s "$out" 2>/dev/null) bytes)"
	else
		fail "export $kind: exit $status"
		tail -20 "$WORK/export-$kind.log" | sed 's/^/godot-e4: export log: /'
		continue
	fi
	# 4. The game, unpacked: a release export runs the release template.
	mkdir -p "$WORK/x-$kind"
	if ! (cd "$WORK/x-$kind" && package extract "$out" >/dev/null 2>&1); then
		fail "package extract $kind"
		continue
	fi
	game="$WORK/x-$kind/apps/E4 Project/E4 Project"
	limited 60 "$game" >"$WORK/game-$kind.log" 2>&1
	status=$?
	want=true
	[ "$kind" = release ] && want=false
	if grep -q "godot-e4-game: hello debug $want" "$WORK/game-$kind.log"; then
		ok "game $kind (exit $status)"
	else
		fail "game $kind: exit $status"
		tail -20 "$WORK/game-$kind.log" | sed 's/^/godot-e4: game log: /'
	fi
done

# 5. project.godot opened as Tracker opens it: the roster launches the
# editor with a B_REFS_RECEIVED message, and the editor opens that project.
running() { roster 2>/dev/null | grep -q "$SIGNATURE"; }
if running; then
	fail "a Godot editor already runs; quit it first"
else
	open "$WORK/project.godot"
	title=""
	for _ in $(seq 1 120); do
		count="$(hey "$SIGNATURE" count Window 2>/dev/null | sed -n 's/.*"result" (B_INT32_TYPE) : \([0-9]*\).*/\1/p')"
		for index in $(seq 0 $(( ${count:-0} - 1 ))); do
			name="$(hey "$SIGNATURE" get Title of Window "$index" 2>/dev/null | sed -n 's/.*"result" (B_STRING_TYPE) : "\(.*\)".*/\1/p')"
			case "$name" in
				*"E4 Project"*) title="$name" ;;
			esac
		done
		[ -n "$title" ] && break
		sleep 1
	done
	if [ -n "$title" ]; then
		ok "open project.godot: editor window \"$title\""
	else
		fail "open project.godot: no editor window with \"E4 Project\" after 120 s"
		roster 2>/dev/null | grep -i godot | sed 's/^/godot-e4: roster: /'
	fi
	hey "$SIGNATURE" quit >/dev/null 2>&1
	for _ in $(seq 1 60); do
		running || break
		sleep 1
	done
	if running; then fail "the editor did not quit"; else ok "editor quit"; fi
fi

cd "$HOME" && [ "$failed" = 0 ] && rm -rf "$WORK"
[ "$failed" = 0 ] || say "kept $WORK"
if [ "$failed" = 0 ]; then say "done ok"; else say "done FAIL"; fi
exit "$failed"
