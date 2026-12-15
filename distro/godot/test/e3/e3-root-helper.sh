#!/bin/bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step E3, QEMU only: installs and removes the test's package as root for
# run-e3.sh, which runs as the signed-in account (installing a system
# package needs uid 0 or the administrator prompt; docs/MULTIUSER.md,
# "Packages and Installer"). Never on a computer someone uses.
#
#   e3-root-helper.sh <queue folder> <uid> [seconds]
#
#   e3-root-helper.sh --check-package <file>   only the package checks
#
# Run as root from a copy that root owns and only root can change (the
# file and its folder), never from the account's folder: for example
# /boot/system/non-packaged/e3-helper/e3-root-helper.sh, mode 0755, in a
# folder of mode 0755, both owned by root. <queue folder> is run-e3.sh's
# folder "queue" (it belongs to <uid>); the helper only reads there and
# never writes or removes anything in it.
#
# Requests, one line in <queue>/request (a plain file of <uid>, not a
# link): "<verb> <argument> <nonce>", the nonce 8 to 64 letters or digits.
#   hello <pid> <nonce>        the test's process; the helper quits when it ends
#   install <name> <nonce>     <name> is e3-host.hpkg, e3-r5.hpkg or
#                              e3-embed.hpkg, a plain file in <queue>
#   uninstall e3_game <nonce>
#   quit - <nonce>
# A package is copied into root's own folder and checked there before it
# is installed: the name e3_game, no scripts, users, groups, settings
# files or other packages' places, and only these paths: apps/E3 Game/...,
# data/deskbar/menu/Applications/E3 Game and .PackageInfo; and every
# package it requires must be provided by an installed package. The helper
# does not use pkgman (the image has repositories, so pkgman could add
# other packages): it moves the checked copy into /boot/system/packages,
# where the package daemon activates it, and waits until the program is
# there; uninstall removes that file (any e3_game-*.hpkg there whose name
# is e3_game) and waits until the program is gone.
# The answer "<nonce> <exit code>" goes to /boot/system/var/e3-helper/<nonce>
# (folder mode 0711, file 0644); the log is /boot/system/var/e3-helper/log/
# helper.log (folder 0755, file 0644, so the account can read it).
# The helper stops after [seconds] (default 1800), at "quit", or when the
# test's process is gone.
set -u
QUEUE="${1:-}"
OWNER="${2:-}"
LIMIT="${3:-1800}"
STATE=/boot/system/var/e3-helper
ALLOWED_PACKAGES=" e3-host.hpkg e3-r5.hpkg e3-embed.hpkg "
PACKAGES=/boot/system/packages
INSTALLED_FILE="$PACKAGES/e3_game-e3-test.hpkg"
APP="/boot/system/apps/E3 Game/E3 Game"
APP_DIR="/boot/system/apps/E3 Game"
WAIT=90

say() {
	echo "$1"
	echo "$1" 2>/dev/null >/dev/dprintf
	[ -d "$STATE/log" ] && echo "$1" >>"$STATE/log/helper.log"
}
die() { say "godot-e3: root-helper FAIL $1"; exit 1; }

PACKAGE="${PACKAGE:-package}"
# The checks on root's copy of the package.
package_is_the_game() { # <file>
	local info paths line
	info="$("$PACKAGE" list -i "$1" 2>&1)" || { say "godot-e3: root-helper refuses: package list -i failed"; return 1; }
	printf '%s\n' "$info" | grep -qx $'\tname: e3_game' || { say "godot-e3: root-helper refuses: the package is not e3_game"; return 1; }
	while IFS= read -r line; do
		case "$line" in
			"package-attributes:"|$'\t'name:*|$'\t'summary:*|$'\t'description:*|$'\t'vendor:*|$'\t'packager:*) ;;
			$'\t'architecture:*|$'\t'version:*|$'\t'copyright:*|$'\t'license:*|$'\t'provides:*|$'\t'requires:*) ;;
			*) say "godot-e3: root-helper refuses: the package has more than a game needs"; return 1 ;;
		esac
	done <<<"$info"
	paths="$("$PACKAGE" list -p "$1" 2>&1)" || { say "godot-e3: root-helper refuses: package list -p failed"; return 1; }
	while IFS= read -r line; do
		case "$line" in
			apps|"apps/E3 Game"|data|data/deskbar|data/deskbar/menu|data/deskbar/menu/Applications) ;;
			"data/deskbar/menu/Applications/E3 Game"|.PackageInfo) ;;
			"apps/E3 Game/"*/*) say "godot-e3: root-helper refuses: a path below apps/E3 Game/<file>"; return 1 ;;
			"apps/E3 Game/"*) ;;
			*) say "godot-e3: root-helper refuses: a path outside the game's places"; return 1 ;;
		esac
	done <<<"$paths"
	return 0
}

# Only the package checks, as any account (check-e3-host.sh uses this):
#   e3-root-helper.sh --check-package <file>
if [ "$QUEUE" = --check-package ]; then
	package_is_the_game "$OWNER"
	exit $?
fi

[ "$(id -u)" = 0 ] || die "must run as root, not $(id)"
case "$OWNER" in ''|*[!0-9]*) die "uid '$OWNER' is not a number" ;; esac
[ "$OWNER" != 0 ] || die "the queue must belong to the signed-in account, not root"
case "$LIMIT" in ''|*[!0-9]*) die "seconds '$LIMIT' is not a number" ;; esac

# Root runs only a copy that nobody else can change.
SELF="$(realpath "$0" 2>/dev/null)" || die "cannot find this script"
for f in "$SELF" "$(dirname "$SELF")"; do
	[ "$(stat -c %u "$f")" = 0 ] || die "$f does not belong to root; run a root-owned copy"
	mode="$(stat -c %a "$f")"
	[ $((8#$mode & 8#022)) = 0 ] || die "$f is writable by others (mode $mode); run a root-owned copy"
done

# Root's own folder, under /boot/system/var (only root writes there).
if [ -e "$STATE" ] || [ -L "$STATE" ]; then
	[ ! -L "$STATE" ] && [ -d "$STATE" ] && [ "$(stat -c %u "$STATE")" = 0 ] \
		|| die "$STATE is not a folder of root"
	rm -rf "$STATE"
fi
mkdir -m 0711 "$STATE" && mkdir -m 0755 "$STATE/log" && mkdir -m 0700 "$STATE/work" \
	&& touch "$STATE/log/helper.log" && chmod 0644 "$STATE/log/helper.log" \
	|| die "cannot make $STATE"

# The queue: a folder of <uid>, not a link (run-e3.sh makes it; wait up
# to 5 minutes for it).
for _ in $(seq 300); do
	[ -d "$QUEUE" ] && break
	sleep 1
done
[ -d "$QUEUE" ] && [ ! -L "$QUEUE" ] || die "$QUEUE is not a folder"
[ "$(stat -c %u "$QUEUE")" = "$OWNER" ] || die "$QUEUE does not belong to uid $OWNER"
QUEUE_REAL="$(realpath "$QUEUE")"

answer() { # <nonce> <code>
	printf '%s %s\n' "$1" "$2" >"$STATE/.answer" && chmod 0644 "$STATE/.answer" \
		&& mv "$STATE/.answer" "$STATE/$1"
	say "godot-e3: root-helper answered $2"
}

# The resolvable name of a "requires:" or "provides:" value, in lower case
# (Haiku compares resolvable names without case): up to a space or an
# operator.
resolvable_name() { # <value>
	printf '%s\n' "$1" | sed -e 's/[ <>=!].*//' | tr '[:upper:]' '[:lower:]'
}

# What the active packages (the files directly in /boot/system/packages)
# provide, read once per run and kept in work/provides: the test only
# adds and removes e3_game, which provides nothing another package needs.
PROVIDED=""
read_provides() {
	local p t0 count=0
	[ -n "$PROVIDED" ] && return 0
	t0=$(date +%s)
	for p in "$PACKAGES"/*.hpkg; do
		[ -f "$p" ] && [ ! -L "$p" ] || continue
		case "$(basename "$p")" in e3_game-*) continue ;; esac
		count=$((count + 1))
		"$PACKAGE" list -i "$p" 2>/dev/null | sed -n 's/^\tprovides: //p' \
			| sed -e 's/[ <>=!].*//' | tr '[:upper:]' '[:lower:]'
	done | sort -u >"$STATE/work/provides"
	PROVIDED="$STATE/work/provides"
	say "godot-e3: root-helper read what the packages provide in $(($(date +%s) - t0)) s"
}

# Every package the copy requires must be provided by an active package.
# The version is not compared: the image the test runs on is the one it
# was built for.
requires_installed() { # <file>
	local wants line name missing=0
	wants="$("$PACKAGE" list -i "$1" 2>/dev/null | sed -n 's/^\trequires: //p')"
	[ -z "$wants" ] && return 0
	read_provides
	while IFS= read -r line; do
		name="$(resolvable_name "$line")"
		if ! grep -qxF "$name" "$PROVIDED"; then
			say "godot-e3: root-helper refuses install: no installed package provides $name"
			missing=1
		fi
	done <<<"$wants"
	[ "$missing" = 0 ]
}

# Waits up to $WAIT seconds for the program to appear (activated) or to
# go away (deactivated).
wait_for_app() { # present|gone
	local i
	for i in $(seq "$WAIT"); do
		case "$1" in
			present) [ -f "$APP" ] && { say "godot-e3: root-helper the package daemon made it active in $i s"; return 0; } ;;
			gone) [ ! -e "$APP_DIR" ] && { say "godot-e3: root-helper the package daemon removed it in $i s"; return 0; } ;;
		esac
		sleep 1
	done
	say "godot-e3: root-helper the package daemon did not finish in $WAIT s ($1)"
	return 1
}

# The active files of package e3_game (from this helper or an earlier
# pkgman install, whose file name starts with the package name).
installed_files() {
	local p
	for p in "$PACKAGES"/e3_game-*.hpkg; do
		[ -f "$p" ] && [ ! -L "$p" ] || continue
		"$PACKAGE" list -i "$p" 2>/dev/null | grep -qx $'\tname: e3_game' && printf '%s\n' "$p"
	done
}

uninstall_package() {
	local files p
	files="$(installed_files)"
	if [ -z "$files" ]; then
		say "godot-e3: root-helper uninstall: e3_game is not installed"
		[ ! -e "$APP_DIR" ]
		return
	fi
	while IFS= read -r p; do
		say "godot-e3: root-helper removes $(basename "$p")"
		rm -f "$p" || return 1
	done <<<"$files"
	wait_for_app gone
}

install_package() { # <name>
	local name="$1" source copy
	case "$ALLOWED_PACKAGES" in *" $name "*) ;; *) say "godot-e3: root-helper refuses install: not one of the test's packages"; return 1 ;; esac
	source="$QUEUE/$name"
	if [ -L "$source" ] || [ ! -f "$source" ] || [ "$(stat -c %u "$source")" != "$OWNER" ] \
		|| [ "$(realpath "$source")" != "$QUEUE_REAL/$name" ]; then
		say "godot-e3: root-helper refuses install: $name is not a plain file of uid $OWNER in the queue"
		return 1
	fi
	copy="$STATE/work/$name"
	rm -f "$copy"
	# -P: a link stays a link, and the check below refuses it.
	cp -P "$source" "$copy" || { say "godot-e3: root-helper refuses install: copy failed"; return 1; }
	if [ -L "$copy" ] || [ ! -f "$copy" ]; then
		say "godot-e3: root-helper refuses install: the copy is not a plain file"
		rm -f "$copy"
		return 1
	fi
	local rc=1 t0
	t0=$(date +%s)
	if package_is_the_game "$copy" && requires_installed "$copy"; then
		say "godot-e3: root-helper checked the package in $(($(date +%s) - t0)) s"
		if [ -n "$(installed_files)" ]; then
			say "godot-e3: root-helper refuses install: e3_game is already installed"
		else
			# The same volume: the package daemon sees the whole file at once.
			chmod 0444 "$copy" && mv -f "$copy" "$INSTALLED_FILE" && wait_for_app present
			rc=$?
			if [ "$rc" != 0 ] && [ -f "$INSTALLED_FILE" ]; then
				rm -f "$INSTALLED_FILE"
				wait_for_app gone
			fi
		fi
	fi
	rm -f "$copy"
	return "$rc"
}

say "godot-e3: root-helper ready: queue $QUEUE (uid $OWNER), answers in $STATE, for at most $LIMIT s"
start=$(date +%s)
last=""
test_pid=""
while [ $(($(date +%s) - start)) -lt "$LIMIT" ]; do
	if [ -n "$test_pid" ] && ! kill -0 "$test_pid" 2>/dev/null; then
		say "godot-e3: root-helper stops: the test's process $test_pid is gone"
		exit 0
	fi
	request="$QUEUE/request"
	if [ -L "$request" ] || [ ! -f "$request" ] || [ "$(stat -c %u "$request" 2>/dev/null)" != "$OWNER" ]; then
		sleep 1
		continue
	fi
	verb="" arg="" nonce="" extra=""
	read -r verb arg nonce extra <"$request"
	if ! [[ "$nonce" =~ ^[A-Za-z0-9]{8,64}$ ]] || [ -n "$extra" ]; then
		# The request is not repeated in the log: it is the account's text.
		[ "$last" = "bad" ] || say "godot-e3: root-helper refuses a request that is not \"<verb> <argument> <nonce>\""
		last="bad"
		sleep 1
		continue
	fi
	if [ "$nonce" = "$last" ] || [ -e "$STATE/$nonce" ]; then
		sleep 1
		continue
	fi
	last="$nonce"
	rc=1
	case "$verb" in
		hello)
			if [[ "$arg" =~ ^[0-9]+$ ]] && kill -0 "$arg" 2>/dev/null; then
				test_pid="$arg"
				say "godot-e3: root-helper serves the test's process $test_pid"
				rc=0
			else
				say "godot-e3: root-helper refuses hello: no such process"
			fi ;;
		install)
			say "godot-e3: root-helper install $arg"
			install_package "$arg"
			rc=$? ;;
		uninstall)
			if [ "$arg" = e3_game ]; then
				say "godot-e3: root-helper uninstall e3_game"
				uninstall_package
				rc=$?
			else
				say "godot-e3: root-helper refuses uninstall: only e3_game"
			fi ;;
		quit)
			say "godot-e3: root-helper quits"
			answer "$nonce" 0
			exit 0 ;;
		*)
			say "godot-e3: root-helper refuses: only hello, install, uninstall and quit" ;;
	esac
	answer "$nonce" "$rc"
done
say "godot-e3: root-helper stops after $LIMIT s"
exit 0
