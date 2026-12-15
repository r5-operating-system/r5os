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
#
# Installing a system package needs uid 0 or a Yes in the administrator
# prompt; group admin alone is not enough (package_daemon,
# sender_may_modify_location(); docs/MULTIUSER.md, "Packages and
# Installer"), and in a Terminal the way is sudo, which asks a password.
# So the test tries pkgman as the signed-in account first and logs the
# refusal as "known", then hands install and uninstall to a helper that
# runs as root:
#   run-e3.sh root-helper [seconds]   as root (a launch_daemon job), first
#   run-e3.sh                         as the signed-in account, in a Terminal
# The helper takes only "install <file>.hpkg" and "uninstall e3_game" from
# queue/ in this folder, and stops at "quit" or after [seconds] (3600).
#   EDITOR    the editor (default: godot.r5.editor.x86_64 next to this folder)
#   TEMPLATE  the R5 template (default: godot.r5.template_debug.x86_64 there)
HERE="$(cd "$(dirname "$0")" && pwd)"
EDITOR="${EDITOR:-$HERE/../godot.r5.editor.x86_64}"
TEMPLATE="${TEMPLATE:-$HERE/../godot.r5.template_debug.x86_64}"
say() { echo "$1"; echo "$1" > /dev/dprintf; }
# Where this script and the editor stand, and the folders the editor and
# the game use, with owners and modes.
state() { # <when>
	local data
	data="$(finddir B_USER_DATA_DIRECTORY 2>/dev/null)"
	say "godot-e3: state $1: cwd $(pwd) $(ls -ld "$(pwd)" 2>&1)"
	for d in "${TMPDIR:-/tmp}" "$data" "$data/godot" "$data/godot/app_userdata" "$data/godot/app_userdata/"*; do
		[ -n "$d" ] && say "godot-e3: state $1: $(ls -ld "$d" 2>&1)"
	done
}
say_lines() { while IFS= read -r line; do say "$line"; done <<<"$1"; }
# The working-folder round trip the editor makes after it is in a folder
# (DirAccessUnix::change_dir(): getcwd(), chdir() there, chdir() back to
# what getcwd() gave), in a new folder under <base>, each step in a process
# of its own. /tmp is a link to /boot/system/cache/tmp, a shine-through
# folder of packagefs; the home is plain BFS. Prints one "probe" line: ok,
# or BROKEN with the step that failed.
probe_cwd() { # <when> <base>
	local d logical real back listing
	if ! d="$(mktemp -d "$2/godot-e3-probe-XXXXXX" 2>&1)"; then
		say "godot-e3: probe $1 $2: BROKEN mktemp: $d"
		return
	fi
	if ! logical="$(cd "$d" 2>&1 && pwd 2>&1)"; then
		say "godot-e3: probe $1 $2: BROKEN cd $d: $logical"
	elif ! real="$(cd "$d" && /bin/pwd -P 2>&1)"; then
		say "godot-e3: probe $1 $2: BROKEN getcwd (/bin/pwd -P) in $d: $real"
	elif ! back="$(cd / && cd "$real" 2>&1 && /bin/pwd -P 2>&1)"; then
		say "godot-e3: probe $1 $2: BROKEN cd back to getcwd's $real: $back"
	elif [ "$back" != "$real" ]; then
		say "godot-e3: probe $1 $2: BROKEN cd back to $real gives $back"
	else
		say "godot-e3: probe $1 $2: ok $logical getcwd $real realpath $(cd "$d" && realpath . 2>&1)"
	fi
	listing="$(ls -ld "$d" "${real:-$d}" 2>&1 | tr '\n' ' ')"
	say "godot-e3: probe $1 $2: $listing"
	rm -rf "$d"
}
probe_all() { # <when>
	probe_cwd "$1" /tmp
	probe_cwd "$1" /boot/system/cache/tmp
	probe_cwd "$1" "$HOME"
}
failed=0
fail() { say "godot-e3: FAIL $1"; failed=1; }
ok() { say "godot-e3: ok $1"; }

chmod +x "$EDITOR" "$TEMPLATE" 2>/dev/null || true
QUEUE="$HERE/queue"

if [ "$1" = root-helper ]; then
	OUT="$QUEUE/log"
	mkdir -p "$OUT"
else
	OUT="${TMPDIR:-/tmp}/godot-e3"
	rm -rf "$OUT"
	mkdir -p "$OUT"
fi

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

# Runs pkgman with its output in <tag>.out and .err (two files: pkgman's
# stdout is buffered when it is a file, so with 2>&1 an error printed to
# stderr lands before the change list), then logs both, every line, and
# the exit code. After a failure also who runs it, the packages folder
# and the last 20 syslog lines.
run_pkgman() { # <tag> pkgman arguments...
	local tag="$1"
	shift
	pkgman "$@" >"$OUT/$tag.out" 2>"$OUT/$tag.err" </dev/null
	local rc=$?
	say "godot-e3: $tag pkgman $* exit $rc"
	while IFS= read -r line; do say "godot-e3: $tag out: $line"; done <"$OUT/$tag.out"
	while IFS= read -r line; do say "godot-e3: $tag err: $line"; done <"$OUT/$tag.err"
	if [ "$rc" != 0 ]; then
		say "godot-e3: $tag id: $(id)"
		say "godot-e3: $tag packages: $(ls -ld /boot/system/packages /boot/system/packages/administrative 2>&1 | tr '\n' ' ')"
		tail -20 /boot/system/var/log/syslog 2>&1 | while IFS= read -r line; do
			say "godot-e3: $tag syslog: $line"
		done
	fi
	return "$rc"
}

# The helper (as root): one request at a time, request -> done.
root_helper() { # [seconds]
	if [ "$(id -u)" != 0 ]; then
		say "godot-e3: FAIL root-helper must run as root, not $(id)"
		exit 1
	fi
	local limit="${1:-3600}" start owner seen="" now
	start=$(date +%s)
	# queue/ belongs to the owner of this folder (the signed-in account),
	# so that account writes its requests and removes the answers; root
	# writes there anyway. Not 1777: in a sticky folder the account could
	# not remove root's "done".
	owner="$(stat -c %u:%g "$HERE" 2>&1)"
	mkdir -p "$QUEUE" || say "godot-e3: root-helper cannot make $QUEUE"
	chown "$owner" "$QUEUE" 2>&1 | while IFS= read -r line; do say "godot-e3: root-helper chown: $line"; done
	chmod 0755 "$QUEUE"
	rm -f "$QUEUE/request" "$QUEUE/done" "$QUEUE/request.new"
	say "godot-e3: root-helper ready in $QUEUE for $limit s, folder $(ls -ld "$QUEUE" 2>&1), owner of $HERE $owner"
	while [ $(($(date +%s) - start)) -lt "$limit" ]; do
		# Every change in the folder, so a request that is never taken
		# shows where it went.
		now="$(ls -la "$QUEUE" 2>&1 | grep -v ' \.\.\?$' | grep -v ' log$' | grep -v '^total')"
		if [ "$now" != "$seen" ]; then
			seen="$now"
			while IFS= read -r line; do say "godot-e3: root-helper sees $line"; done <<<"$now"
		fi
		if [ ! -f "$QUEUE/request" ]; then
			sleep 1
			continue
		fi
		local cmd="" arg="" rc=1
		read -r cmd arg <"$QUEUE/request"
		say "godot-e3: root-helper request: $cmd $arg"
		rm -f "$QUEUE/request"
		case "$cmd" in
			install)
				if [ ! -e "$arg" ]; then
					say "godot-e3: root-helper refuses install: $arg does not exist"
				elif [ -L "$arg" ]; then
					say "godot-e3: root-helper refuses install: $arg is a link"
				elif [ ! -f "$arg" ]; then
					say "godot-e3: root-helper refuses install: $arg is not a file"
				elif [ "${arg%.hpkg}" = "$arg" ]; then
					say "godot-e3: root-helper refuses install: $arg does not end in .hpkg"
				else
					run_pkgman root-install install -y "$arg"
					rc=$?
				fi ;;
			uninstall)
				if [ "$arg" = e3_game ]; then
					run_pkgman root-uninstall uninstall -y e3_game
					rc=$?
				else
					say "godot-e3: root-helper refuses uninstall of '$arg' (only e3_game)"
				fi ;;
			quit)
				say "godot-e3: root-helper quits"
				echo 0 >"$QUEUE/done"
				exit 0 ;;
			*)
				say "godot-e3: root-helper refuses '$cmd' (only install, uninstall, quit)" ;;
		esac
		if echo "$rc" >"$QUEUE/done"; then
			chown "$owner" "$QUEUE/done" 2>/dev/null
			say "godot-e3: root-helper answered $rc"
		else
			say "godot-e3: root-helper cannot write $QUEUE/done"
		fi
	done
	say "godot-e3: root-helper stops after $limit s"
	exit 0
}

# From the test (signed-in account): ask the helper, wait up to 120 s.
as_root() { # <command> <argument>
	local error
	rm -f "$QUEUE/done"
	if ! error="$( { echo "$1 $2" >"$QUEUE/request.new" && mv "$QUEUE/request.new" "$QUEUE/request"; } 2>&1)"; then
		say "godot-e3: FAIL cannot write the request for the root helper: $error; $(ls -ld "$QUEUE" 2>&1)"
		failed=1
		return 1
	fi
	say "godot-e3: asked the root helper: $1 $2"
	if ! wait_for '[ -f "$QUEUE/done" ]' 120; then
		say "godot-e3: FAIL no answer from the root helper (run-e3.sh root-helper, as root); queue: $(ls -la "$QUEUE" 2>&1 | tr '\n' ' ')"
		rm -f "$QUEUE/request"
		failed=1
		return 1
	fi
	local rc
	rc="$(cat "$QUEUE/done")"
	rm -f "$QUEUE/done" || say "godot-e3: cannot remove $QUEUE/done"
	say "godot-e3: the root helper answered $rc"
	return "$rc"
}

# Install or uninstall: as this account first; when that is the refusal
# for a non-root account, log it as known and let the root helper do it.
pkgman_try() { # <tag> <install|uninstall> <argument>
	if run_pkgman "$1-$2" "$2" -y "$3"; then
		return 0
	fi
	if [ "$(id -u)" != 0 ] \
		&& grep -q "Only an administrator" "$OUT/$1-$2.err" "$OUT/$1-$2.out"; then
		say "godot-e3: known $1 pkgman $2 as $(id -un) refused: system packages need uid 0 or the administrator prompt (sudo in a Terminal); $KNOWN_ISSUE"
		used_helper=1
		as_root "$2" "$3"
		return $?
	fi
	return 1
}
# Every package change is followed by the working-folder probe in /tmp, so
# the log shows after which transaction a folder there breaks.
pkgman_step() { # <tag> <install|uninstall> <argument>
	local status
	pkgman_try "$@"
	status=$?
	probe_cwd "after $1 $2" /tmp
	return "$status"
}
used_helper=0
KNOWN_ISSUE="by design, docs/MULTIUSER.md \"Packages and Installer\""

install_and_run() { # <file> <tag> <pck: beside|embedded>
	if pkgman_step "$2" install "$1"; then
		ok "$2 pkgman install"
	else
		fail "$2 pkgman install"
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
		# Haiku's ps: team, id, threads, gid, uid. The game should run as
		# the account that opened it.
		ps 2>/dev/null | grep -F "E3 Game" | grep -v grep | while IFS= read -r line; do
			say "godot-e3: $2 game ps: $line"
		done
		say "godot-e3: $2 this script's uid $(id -u)"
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
	state "after the $2 game"

	if pkgman_step "$2" uninstall e3_game; then
		ok "$2 pkgman uninstall"
	else
		fail "$2 pkgman uninstall"
	fi
	wait_for '[ ! -e "$APP" ] && [ ! -e "$LINK" ]' 30 && ok "$2 removed" || fail "$2 still installed"
}

if [ "$1" = root-helper ]; then
	root_helper "$2"
fi

say "godot-e3: id $(id)"
grep -E '^(admin|users|wheel):' /etc/group 2>&1 | while IFS= read -r line; do
	say "godot-e3: group $line"
done
say "godot-e3: installed haiku $(package list -i /boot/system/packages/haiku-*.hpkg 2>/dev/null | grep -m1 'version:' | tr -d '\t')"

# A package from an earlier run would make pkgman refuse.
if [ -e "$APP" ]; then
	pkgman_step leftover uninstall e3_game
fi

# Both exports first, before any installed game has run: the third run on
# 15 Dec 2026 (8158c39) exported the embedded package after two games had
# run, and the editor could not enter its folders (chdir() back to its
# working folder failed, so every change_dir() failed). The late export at
# the end repeats it after the games, with the state logged around it.
exported_r5=0
exported_embed=0
state "before the exports"
probe_all "before the exports"
if out="$(bash "$HERE/export-e3.sh" "$EDITOR" "$TEMPLATE" "$OUT/e3-r5.hpkg")"; then
	say_lines "$out"
	exported_r5=1
else
	say_lines "$out"
	fail "r5 export"
fi
if out="$(bash "$HERE/export-e3.sh" "$EDITOR" "$TEMPLATE" "$OUT/e3-embed.hpkg" embed)"; then
	say_lines "$out"
	exported_embed=1
else
	say_lines "$out"
	fail "embed export"
fi

if [ -f "$HERE/e3-host.hpkg" ]; then
	check_package "$HERE/e3-host.hpkg" host
	install_and_run "$HERE/e3-host.hpkg" host beside
else
	say "godot-e3: no e3-host.hpkg, host package skipped"
fi

if [ "$exported_r5" = 1 ]; then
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
fi

if [ "$exported_embed" = 1 ]; then
	check_package "$OUT/e3-embed.hpkg" embed
	install_and_run "$OUT/e3-embed.hpkg" embed embedded
fi

# The same export again, after the games ran.
state "before the late export"
probe_all "before the late export"
if out="$(bash "$HERE/export-e3.sh" "$EDITOR" "$TEMPLATE" "$OUT/e3-late.hpkg" embed)"; then
	say_lines "$out"
	ok "late export after the games ran"
else
	say_lines "$out"
	fail "late export after the games ran"
fi
state "after the late export"
probe_all "after the late export"

# Once more with the project copy and the package in the home (BFS, not
# under packagefs). If this one passes and the one in /tmp failed, the
# folders under /boot/system/cache are what broke.
HOME_TMP="$HOME/e3tmp"
rm -rf "$HOME_TMP"
mkdir -p "$HOME_TMP"
if out="$(TMPDIR="$HOME_TMP" bash "$HERE/export-e3.sh" "$EDITOR" "$TEMPLATE" "$HOME_TMP/e3-late-home.hpkg" embed)"; then
	say_lines "$out"
	ok "late export in the home after the games ran"
else
	say_lines "$out"
	fail "late export in the home after the games ran"
fi
rm -rf "$HOME_TMP"

[ "$used_helper" = 1 ] && as_root quit -
[ "$failed" = 0 ] && say "godot-e3: done ok" || say "godot-e3: done failed"
exit "$failed"
