#!/bin/bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step E3, QEMU only: installs and removes the test's package as root for
# run-e3.sh, which runs as the signed-in account (installing a system
# package needs uid 0 or the administrator prompt; docs/MULTIUSER.md,
# "Packages and Installer"). Never on a computer someone uses.
#
#   e3-root-helper.sh <queue folder> <uid> <template> [seconds]
#
#   e3-root-helper.sh --check-package <file> <template>   only the package checks
#
# Run as root from a copy that root owns and only root can change (the
# file and its folder), never from the account's folder: for example
# /boot/system/non-packaged/e3-helper/e3-root-helper.sh, mode 0755, in a
# folder of mode 0755, both owned by root. <queue folder> is run-e3.sh's
# folder "queue" (it belongs to <uid>); the helper only reads there and
# never writes or removes anything in it. <template> is the Godot debug
# template the games were exported from (godot.r5.template_debug.x86_64),
# a copy that root owns and only root can change, like this script: the
# game's program must be that file byte for byte, or, with the .pck
# embedded, that file with the .pck after it and only the section table
# changed (fixup_embedded_pck()), which the loader does not read.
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
# files or other packages' places, and only these paths: apps/E3 Game/
# E3 Game (the template, see above), apps/E3 Game/E3 Game.pck,
# data/deskbar/menu/Applications/E3 Game and .PackageInfo, with the modes
# the exporter writes and no setuid or setgid bit (packagefs shows every
# file as root's, so such a bit would make a root program); and every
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
# test's process is gone. It reads the account's files only through a
# time limit (limited, bash alone), so a FIFO put in place of one cannot stop it.
set -u
QUEUE="${1:-}"
OWNER="${2:-}"
TEMPLATE="${3:-}"
LIMIT="${4:-1800}"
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

# Runs a command with a time limit, in bash alone: timeout(1) gave no output
# and no answer on R5 (E3 QEMU run of 15 Dec). Returns the command's exit
# code, or 124 when it was stopped after <seconds>.
limited() { # <seconds> <command>...
	local tenths=$(($1 * 10)) pid rc
	shift
	"$@" &
	pid=$!
	while kill -0 "$pid" 2>/dev/null; do
		if [ "$tenths" -le 0 ]; then
			kill -KILL "$pid" 2>/dev/null
			wait "$pid" 2>/dev/null
			rc=$?
			[ "$rc" -ge 128 ] && return 124
			return "$rc"
		fi
		sleep 0.1
		tenths=$((tenths - 1))
	done
	wait "$pid"
}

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
			"apps/E3 Game/E3 Game"|"apps/E3 Game/E3 Game.pck") ;;
			*) say "godot-e3: root-helper refuses: a path outside the game's places"; return 1 ;;
		esac
	done <<<"$paths"
	# The modes, from the full listing (Haiku's "package list" prints them
	# like ls, with s for a set-user or set-group bit on an executable).
	# Only those the exporter writes: folders and the program 0755, other
	# files 0644, links 0777. A set bit without x shows as "-", and then
	# nobody can run the file.
	modes="$("$PACKAGE" list "$1" 2>&1 | sed -n 's/.*  \([-dl?][-rwxsStT]\{9\}\)\( .*\)\{0,1\}$/\1/p')" \
		|| { say "godot-e3: root-helper refuses: package list failed"; return 1; }
	[ "$(printf '%s\n' "$modes" | grep -c .)" = "$(printf '%s\n' "$paths" | grep -c .)" ] \
		|| { say "godot-e3: root-helper refuses: the listing's modes do not match its paths"; return 1; }
	while IFS= read -r line; do
		case "$line" in
			drwxr-xr-x|-rwxr-xr-x|-rw-r--r--|lrwxrwxrwx) ;;
			*) say "godot-e3: root-helper refuses: an entry of mode $line"; return 1 ;;
		esac
	done <<<"$modes"
	return 0
}

# The program in root's copy of the package must be the template: the same
# bytes, or (.pck embedded) the template's bytes followed by the .pck, with
# changes only inside the ELF section header table, which the exporter
# points at the .pck (fixup_embedded_pck()) and the loader does not read.
program_is_the_template() { # <package copy>
	local dir="$STATE/work/program" program size tsize shoff shnum shentsize first last
	rm -rf "$dir" && mkdir -m 0700 "$dir" || return 1
	if ! (cd "$dir" && "$PACKAGE" extract "$1" "apps/E3 Game/E3 Game" >/dev/null 2>&1); then
		say "godot-e3: root-helper refuses: the program could not be extracted"
		rm -rf "$dir"
		return 1
	fi
	program="$dir/apps/E3 Game/E3 Game"
	if [ -L "$program" ] || [ ! -f "$program" ] || [ $((8#$(stat -c %a "$program") & 8#7000)) != 0 ]; then
		say "godot-e3: root-helper refuses: the program is not a plain file without special bits"
		rm -rf "$dir"
		return 1
	fi
	tsize=$(stat -c %s "$TEMPLATE")
	size=$(stat -c %s "$program")
	if cmp -s "$program" "$TEMPLATE"; then
		say "godot-e3: root-helper the program is the template"
		rm -rf "$dir"
		return 0
	fi
	if [ "$size" -le "$tsize" ]; then
		say "godot-e3: root-helper refuses: the program is not the template"
		rm -rf "$dir"
		return 1
	fi
	# ELF64 little-endian header: e_shoff at 40 (8 bytes), e_shentsize at
	# 58 and e_shnum at 60 (2 bytes each).
	shoff=$(od -An -t u8 -j 40 -N 8 "$TEMPLATE" | tr -d ' ')
	shentsize=$(od -An -t u2 -j 58 -N 2 "$TEMPLATE" | tr -d ' ')
	shnum=$(od -An -t u2 -j 60 -N 2 "$TEMPLATE" | tr -d ' ')
	# cmp -l: one line per differing byte, its position counted from 1.
	read -r first last <<<"$(cmp -l -n "$tsize" "$program" "$TEMPLATE" | awk 'NR == 1 { f = $1 } { l = $1 } END { print f + 0, l + 0 }')"
	rm -rf "$dir"
	if [ "$first" -ge 1 ] && [ $((first - 1)) -ge "$shoff" ] \
		&& [ $((last - 1)) -lt $((shoff + shnum * shentsize)) ]; then
		say "godot-e3: root-helper the program is the template with the .pck embedded"
		return 0
	fi
	if [ "$first" = 0 ]; then
		say "godot-e3: root-helper refuses: the program is the template with bytes after it that no section points at"
	else
		say "godot-e3: root-helper refuses: the program is not the template (bytes $first to $last differ)"
	fi
	return 1
}

# Only the package checks, as any account (check-e3-host.sh uses this):
#   e3-root-helper.sh --check-package <file>
if [ "$QUEUE" = --check-package ]; then
	TEMPLATE="${3:-}"
	[ -f "$TEMPLATE" ] || die "no template '$TEMPLATE'"
	STATE="$(mktemp -d "${TMPDIR:-/tmp}/e3-check-XXXXXX")" || die "no temporary folder"
	mkdir -m 0700 "$STATE/work"
	package_is_the_game "$OWNER" && program_is_the_template "$OWNER"
	rc=$?
	rm -rf "$STATE"
	exit "$rc"
fi

[ "$(id -u)" = 0 ] || die "must run as root, not $(id)"
case "$OWNER" in ''|*[!0-9]*) die "uid '$OWNER' is not a number" ;; esac
[ "$OWNER" != 0 ] || die "the queue must belong to the signed-in account, not root"
case "$LIMIT" in ''|*[!0-9]*) die "seconds '$LIMIT' is not a number" ;; esac

# Root runs only a copy that nobody else can change, and compares the
# games with a template that nobody else can change.
SELF="$(realpath "$0" 2>/dev/null)" || die "cannot find this script"
[ -n "$TEMPLATE" ] || die "no template given"
TEMPLATE="$(realpath "$TEMPLATE" 2>/dev/null)" || die "cannot find the template"
[ -f "$TEMPLATE" ] && [ ! -L "$TEMPLATE" ] || die "$TEMPLATE is not a plain file"
for f in "$SELF" "$(dirname "$SELF")" "$TEMPLATE" "$(dirname "$TEMPLATE")"; do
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
	# -P: a link stays a link, and the check below refuses it. The time
	# limit: a FIFO swapped in after the checks above would block cp.
	local copied
	limited 60 cp -P "$source" "$copy"
	copied=$?
	say "godot-e3: root-helper copied the package: exit $copied"
	if [ "$copied" != 0 ]; then
		say "godot-e3: root-helper refuses install: copy failed (exit $copied, 124 is the time limit)"
		rm -f "$copy"
		return 1
	fi
	if [ -L "$copy" ] || [ ! -f "$copy" ]; then
		say "godot-e3: root-helper refuses install: the copy is not a plain file"
		rm -f "$copy"
		return 1
	fi
	local rc=1 t0
	t0=$(date +%s)
	if package_is_the_game "$copy" && program_is_the_template "$copy" && requires_installed "$copy"; then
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

say "godot-e3: root-helper ready: queue $QUEUE (uid $OWNER), template $TEMPLATE, answers in $STATE, for at most $LIMIT s"
start=$(date +%s)
last=""
seen=""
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
	# Root's own copy of the first 512 bytes, read through a time limit (a
	# FIFO swapped in after the check above would block a read); the copy
	# is a plain file of root, read below.
	# Each step is logged once per new request (its size and time), with
	# its exit code. A request that cannot be read has no nonce to answer
	# to: run-e3.sh shows this log when no answer comes.
	verb="" arg="" nonce="" extra=""
	key="$(stat -c '%s %Y %i' "$request" 2>/dev/null)"
	[ "$key" = "$seen" ] || say "godot-e3: root-helper sees a request ($(stat -c %s "$request" 2>/dev/null) bytes)"
	rm -f "$STATE/work/request"
	limited 5 head -c 512 -- "$request" >"$STATE/work/request" 2>"$STATE/work/request.err"
	got=$?
	[ "$key" = "$seen" ] || say "godot-e3: root-helper read the request: exit $got, $(stat -c %s "$STATE/work/request" 2>/dev/null) bytes$( [ -s "$STATE/work/request.err" ] && printf ', %s' "$(head -c 200 "$STATE/work/request.err" | tr '\n' ' ')")"
	if [ "$got" != 0 ]; then
		[ "$key" = "$seen" ] || say "godot-e3: root-helper cannot read the request (124 is the time limit); it waits for a new one"
		seen="$key"
		sleep 1
		continue
	fi
	read -r verb arg nonce extra <"$STATE/work/request"
	if ! [[ "$nonce" =~ ^[A-Za-z0-9]{8,64}$ ]] || [ -n "$extra" ]; then
		# The request is not repeated in the log: it is the account's text.
		[ "$key" = "$seen" ] || say "godot-e3: root-helper refuses a request that is not \"<verb> <argument> <nonce>\""
		seen="$key"
		sleep 1
		continue
	fi
	seen="$key"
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
