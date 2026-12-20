#!/bin/bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step E4 (docs/design/GODOT-EDITOR.md), in the guest, after the packages
# godot and godot_templates are installed. Run it in a Terminal of the
# signed-in account, on the desktop:
#   ~/godot/e4/run-e4.sh
# It checks:
#   1. the installed files and the editor's signature;
#   2. both templates run a game's pack (e4.pck from export-e4.sh), the
#      debug one as a debug build and the release one as a release build,
#      and refuse --path;
#   3. the type of project.godot;
#   4. the installed editor exports the project as an R5 package with the
#      packaged templates, debug and release; each game says which build it
#      is, and only the debug game has "(DEBUG)" in its window title;
#   5. project.godot opened the way Tracker opens it: an editor window with
#      the project's name, without "(DEBUG)".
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

# window_title <team or signature>: the title of its first window, empty
# when it has none yet.
window_title() {
	hey "$1" get Title of Window 0 2>/dev/null \
		| sed -n 's/.*"result" (B_STRING_TYPE) : "\(.*\)".*/\1/p' | head -1
}

# 1. The installed files.
for path in "$APP" /boot/system/data/deskbar/menu/Applications/Godot \
		/boot/system/data/mime_db/application/x-godot-project \
		/boot/system/documentation/packages/godot/LICENSE.txt \
		/boot/system/documentation/packages/godot/COPYRIGHT.txt \
		/boot/system/documentation/packages/godot_templates/LICENSE.txt \
		/boot/system/documentation/packages/godot_templates/COPYRIGHT.txt; do
	if [ -e "$path" ]; then ok "file $path"; else fail "file $path"; fi
done
FOLDER="$(ls -d /boot/system/data/godot/export_templates/*/ 2>/dev/null | head -1)"
[ -n "$FOLDER" ] || { fail "no /boot/system/data/godot/export_templates/<version>"; say "done FAIL"; exit 1; }
ok "folder $FOLDER"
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

# A folder of its own in the home, not /tmp (#5541).
WORK="$(mktemp -d "$HOME/godot-e4-XXXXXX")" || { fail "no folder in $HOME"; exit 1; }

# 2. A game as an export makes it: the template with the game's pack next
# to it (e4.pck, from export-e4.sh on the host).
PCK="$HERE/e4.pck"
if [ ! -s "$PCK" ]; then
	fail "no $PCK: run export-e4.sh on the host"
else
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
		# Built with Godot's default disable_path_overrides=yes: a game does
		# not run another project given with --path.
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
fi

# 3. The type of project.godot: by the registrar's rules (the sniff rule
# of the package's type), as Tracker sets it.
PROJECT="$WORK/project"
mkdir -p "$PROJECT" && cp -r "$HERE/project/." "$PROJECT/" \
	&& cp "$HERE/export_presets.cfg" "$PROJECT/export_presets.cfg" \
	|| { fail "copy the project to $PROJECT"; say "done FAIL"; exit 1; }
mimeset -f "$PROJECT/project.godot" >/dev/null 2>&1
type="$(catattr BEOS:TYPE "$PROJECT/project.godot" 2>&1)"
case "$type" in
	*application/x-godot-project*) ok "type of project.godot" ;;
	*) fail "type of project.godot: $type" ;;
esac

# 4. Export with the packaged templates (the preset names none), as R5
# packages; then each game, unpacked, with a window.
cd "$PROJECT" || exit 1
limited 300 "$APP" --headless --path "$PROJECT" --import >"$WORK/import.log" 2>&1
say "import exit $?"
for kind in debug release; do
	out="$WORK/e4-$kind.hpkg"
	limited 300 "$APP" --headless --path "$PROJECT" "--export-$kind" "R5" "$out" >"$WORK/export-$kind.log" 2>&1
	status=$?
	if [ "$status" = 0 ] && [ -s "$out" ]; then
		ok "export $kind ($(stat -c %s "$out" 2>/dev/null) bytes)"
	else
		fail "export $kind: exit $status"
		tail -20 "$WORK/export-$kind.log" | sed 's/^/godot-e4: export log: /'
		continue
	fi
	mkdir -p "$WORK/x-$kind"
	if ! (cd "$WORK/x-$kind" && package extract "$out" >/dev/null 2>&1); then
		fail "package extract $kind"
		continue
	fi
	game="$WORK/x-$kind/apps/E4 Project/E4 Project"
	# --wait (main.gd): the game stays 8 s, so its window can be read.
	"$game" -- --wait >"$WORK/game-$kind.log" 2>&1 &
	team=$!
	# The window first has Godot's own title, "Godot"; the project's name
	# comes about half a second later. Wait for it, at most 10 s.
	title=""
	for _ in $(seq 1 50); do
		title="$(window_title "$team")"
		case "$title" in
			*"E4 Project"*) break ;;
		esac
		sleep 0.2
	done
	wait "$team"
	status=$?
	want=true
	[ "$kind" = release ] && want=false
	if grep -q "godot-e4-game: hello debug $want" "$WORK/game-$kind.log"; then
		ok "game $kind (exit $status)"
	else
		fail "game $kind: exit $status"
		tail -20 "$WORK/game-$kind.log" | sed 's/^/godot-e4: game log: /'
	fi
	# Godot adds "(DEBUG)" to a game's title in a build with its debug
	# features (main/main.cpp): the debug template, not the release one.
	case "$kind:$title" in
		debug:*"E4 Project (DEBUG)"*) ok "game debug title \"$title\"" ;;
		release:"E4 Project") ok "game release title \"$title\"" ;;
		*) fail "game $kind title \"$title\"" ;;
	esac
done

# 5. project.godot opened as Tracker opens it: the roster launches the
# editor with a B_REFS_RECEIVED message, and the editor opens that project.
running() { roster 2>/dev/null | grep -q "$SIGNATURE"; }
if running; then
	fail "a Godot editor already runs; quit it first"
else
	open "$PROJECT/project.godot"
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
	case "$title" in
		"") fail "open project.godot: no editor window with \"E4 Project\" after 120 s"
			roster 2>/dev/null | grep -i godot | sed 's/^/godot-e4: roster: /' ;;
		*"(DEBUG)"*) fail "open project.godot: editor title \"$title\" has (DEBUG)" ;;
		*) ok "open project.godot: editor window \"$title\"" ;;
	esac
	hey "$SIGNATURE" quit >/dev/null 2>&1
	for _ in $(seq 1 60); do
		running || break
		sleep 1
	done
	if running; then fail "the editor did not quit"; else ok "editor quit"; fi
fi

cd "$HOME" || exit 1
if [ "$failed" = 0 ]; then
	rm -rf "$WORK"
	say "done ok"
else
	say "kept $WORK"
	say "done FAIL"
fi
exit "$failed"
