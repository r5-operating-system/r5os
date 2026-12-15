#!/bin/bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step E3 in the guest (docs/design/GODOT-EDITOR.md): R5 packages exported
# by Godot install with pkgman and start from the Deskbar menu. Copy
# scripts/build-godot.sh's out folder into the home (with e3-host.hpkg from
# check-e3-host.sh in e3/), then run this script from a Terminal on the
# desktop as an administrator. For each package: Haiku's package tool reads
# it, pkgman installs it, the program has its signature, the Deskbar entry
# is there, the game started through the roster (as the Deskbar does) runs
# under its own signature from the installed folder, and pkgman removes it
# again. Packages: the one exported on the host (if there), one exported by
# the editor here, and one with the .pck inside the program.
# Every "godot-e3:" line also goes to /dev/dprintf (the serial log).
#   EDITOR    the editor (default: godot.r5.editor.x86_64 next to this folder)
#   TEMPLATE  the R5 template (default: godot.r5.template_debug.x86_64 there)
HERE="$(cd "$(dirname "$0")" && pwd)"
EDITOR="${EDITOR:-$HERE/../godot.r5.editor.x86_64}"
TEMPLATE="${TEMPLATE:-$HERE/../godot.r5.template_debug.x86_64}"
say() { echo "$1"; echo "$1" > /dev/dprintf; }
failed=0
fail() { say "godot-e3: FAIL $1"; failed=1; }
ok() { say "godot-e3: ok $1"; }

chmod +x "$EDITOR" "$TEMPLATE" 2>/dev/null || true
OUT="${TMPDIR:-/tmp}/godot-e3"
rm -rf "$OUT"
mkdir -p "$OUT"

APP="/boot/system/apps/E3 Game/E3 Game"
LINK="/boot/system/data/deskbar/menu/Applications/E3 Game"
SIG="application/x-vnd.godot-e3-game"
GAME_LINE="${TMPDIR:-/tmp}/godot-e3-game.txt"

# Wait up to $2 seconds for the test $1 to pass.
wait_for() {
	local i=0
	while [ "$i" -lt "$2" ]; do
		eval "$1" && return 0
		sleep 1
		i=$((i + 1))
	done
	return 1
}

check_package() { # <file> <tag>
	if package list "$1" >"$OUT/$2.list" 2>&1; then
		ok "$2 package list"
	else
		fail "$2 package list: $(head -2 "$OUT/$2.list")"
	fi
	package list -i "$1" >"$OUT/$2.info" 2>&1
	for want in "name: e3_game" "version: 1.2.3-1" "architecture: x86_64"; do
		grep -qF -- "$want" "$OUT/$2.info" && ok "$2 info $want" || fail "$2 info $want"
	done
}

install_and_run() { # <file> <tag> <pck: beside|embedded>
	if pkgman install -y "$1" >"$OUT/$2.install" 2>&1; then
		ok "$2 pkgman install"
	else
		fail "$2 pkgman install: $(tail -2 "$OUT/$2.install")"
		return
	fi
	wait_for '[ -x "$APP" ]' 30 && ok "$2 installed program" || fail "$2 no $APP"
	[ -e "$LINK" ] && ok "$2 deskbar entry" || fail "$2 no deskbar entry"
	catattr BEOS:APP_SIG "$APP" 2>&1 | grep -qF "$SIG" && ok "$2 signature" || fail "$2 signature: $(catattr BEOS:APP_SIG "$APP" 2>&1)"

	# Through the roster, by the Deskbar entry, as a click in the menu does.
	rm -f "$GAME_LINE"
	open "$LINK"
	if wait_for 'roster 2>/dev/null | grep -qF "$SIG"' 30; then
		ok "$2 running as $SIG"
	else
		fail "$2 not in roster as $SIG"
	fi
	if wait_for '[ -s "$GAME_LINE" ]' 30; then
		line="$(cat "$GAME_LINE")"
		say "godot-e3: $2 $line"
		case "$line" in
			*"exe /boot/system/apps/E3 Game/E3 Game pck $3 name E3 Game version 1.2.3"*) ok "$2 game line" ;;
			*) fail "$2 game line" ;;
		esac
	else
		fail "$2 the game wrote no line"
	fi
	wait_for '! roster 2>/dev/null | grep -qF "$SIG"' 30 || fail "$2 game did not quit"

	if pkgman uninstall -y e3_game >"$OUT/$2.uninstall" 2>&1; then
		ok "$2 pkgman uninstall"
	else
		fail "$2 pkgman uninstall: $(tail -2 "$OUT/$2.uninstall")"
	fi
	wait_for '[ ! -e "$APP" ] && [ ! -e "$LINK" ]' 30 && ok "$2 removed" || fail "$2 still installed"
}

# A package from an earlier run would make pkgman refuse.
pkgman uninstall -y e3_game >/dev/null 2>&1

if [ -f "$HERE/e3-host.hpkg" ]; then
	check_package "$HERE/e3-host.hpkg" host
	install_and_run "$HERE/e3-host.hpkg" host beside
else
	say "godot-e3: no e3-host.hpkg, host package skipped"
fi

if out="$(bash "$HERE/export-e3.sh" "$EDITOR" "$TEMPLATE" "$OUT/e3-r5.hpkg")"; then
	say "$out"
	check_package "$OUT/e3-r5.hpkg" r5
	if [ -f "$HERE/e3-host.hpkg" ]; then
		# The same project gives the same files (times aside).
		strip_times() { sed -E 's/[0-9]{4}-[0-9]{2}-[0-9]{2} [0-9:]{8}//' "$1"; }
		package list "$HERE/e3-host.hpkg" >"$OUT/host.list2" 2>&1
		if diff <(strip_times "$OUT/host.list2") <(strip_times "$OUT/r5.list") >"$OUT/lists.diff"; then
			ok "r5 same files as host"
		else
			fail "r5 files differ from host: $(head -4 "$OUT/lists.diff" | tr '\n' ' ')"
		fi
	fi
	install_and_run "$OUT/e3-r5.hpkg" r5 beside
else
	say "$out"
	fail "r5 export"
fi

if out="$(bash "$HERE/export-e3.sh" "$EDITOR" "$TEMPLATE" "$OUT/e3-embed.hpkg" embed)"; then
	say "$out"
	check_package "$OUT/e3-embed.hpkg" embed
	install_and_run "$OUT/e3-embed.hpkg" embed embedded
else
	say "$out"
	fail "embed export"
fi

[ "$failed" = 0 ] && say "godot-e3: done ok" || say "godot-e3: done failed"
exit "$failed"
