#!/bin/bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step E3 in the guest (docs/design/GODOT-EDITOR.md): R5 packages exported
# by Godot install and start from the Deskbar menu. Copy
# scripts/build-godot.sh's out folder into the home (with e3-host.hpkg from
# check-e3-host.sh in e3/), then run this script from a Terminal on the
# desktop as an administrator. For each package: Haiku's package tool reads
# it, it is installed, the program has its signature, the Deskbar entry is
# there, the game started through the roster (as the Deskbar does) runs
# under its own signature from the installed folder, and it is removed
# again. Packages: the one exported on the host (if there), one exported by
# the editor here, and one with the .pck inside the program.
# Every "godot-e3:" line also goes to /dev/dprintf (the serial log).
#
# Installing a system package needs uid 0 or a Yes in the administrator
# prompt; group admin alone is not enough (package_daemon,
# sender_may_modify_location(); docs/MULTIUSER.md, "Packages and
# Installer"), and in a Terminal the way is sudo, which asks a password.
# So the test tries pkgman as the signed-in account first and logs the
# refusal as "known", then asks e3-root-helper.sh, which runs as root, to
# install or remove the package (QEMU only; see that script for how to
# start it). The packages go to the helper through the folder "queue" here.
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

# A new folder of this run's own for the logs and packages.
OUT="$(mktemp -d "${TMPDIR:-/tmp}/godot-e3-XXXXXX")" || { say "godot-e3: FAIL no temporary folder"; exit 1; }
# The queue for the root helper: this account's own folder, emptied (the
# helper may already be waiting for it, so the folder itself stays).
[ -d "$QUEUE" ] || mkdir -m 0755 "$QUEUE" || { say "godot-e3: FAIL cannot make $QUEUE"; exit 1; }
rm -f "$QUEUE"/* "$QUEUE"/.[!.]* 2>/dev/null
HELPER_STATE=/boot/system/var/e3-helper

APP="/boot/system/apps/E3 Game/E3 Game"
LINK="/boot/system/data/deskbar/menu/Applications/E3 Game"
SIG="application/x-vnd.e3-test-game"
# The game writes its line to user://godot-e3-game.txt (project/main.gd):
# started through the roster it does not get this script's environment.
# Godot also logs there, in logs/godot.log.
GAME_DATA="$(finddir B_USER_DATA_DIRECTORY 2>/dev/null)/godot/app_userdata/E3 Game"
GAME_LINE="$GAME_DATA/godot-e3-game.txt"
GAME_LOG="$GAME_DATA/logs/godot.log"
SYSLOG=/boot/system/var/log/syslog

# The runtime_loader lines the syslog got since line $1. A library the
# game needs and cannot load stops it before main(). Godot itself tries
# libiconv and libcharset with dlopen() (drivers/unix/os_unix.cpp) and
# goes on without them, so those are only logged.
loader_errors() { # <syslog line count before the start> <tag>
	local line bad=1
	tail -n +"$(($1 + 1))" "$SYSLOG" 2>/dev/null | grep -F runtime_loader >"$OUT/loader.txt"
	while IFS= read -r line; do
		case "$line" in
			*"open file libiconv"*|*"open file libcharset"*) say "godot-e3: $2 loader (Godot's optional dlopen): $line" ;;
			*) say "godot-e3: $2 loader error: $line"; bad=0 ;;
		esac
	done <"$OUT/loader.txt"
	return "$bad"
}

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

# Asks e3-root-helper.sh (as root) and waits up to 180 s for its answer,
# "<nonce> <exit code>" in a file named by the nonce of this request.
helper_hello=0
helper_ask() { # <verb> <argument>
	local nonce answer error
	nonce="$(head -c 16 /dev/urandom | od -An -tx1 | tr -d ' \n')"
	if ! error="$( { echo "$1 $2 $nonce" >"$QUEUE/request.new" && mv -f "$QUEUE/request.new" "$QUEUE/request"; } 2>&1)"; then
		say "godot-e3: FAIL cannot write the request for the root helper: $error"
		failed=1
		return 1
	fi
	say "godot-e3: asked the root helper: $1 $2"
	if ! wait_for '[ -f "$HELPER_STATE/$nonce" ]' 180; then
		say "godot-e3: FAIL no answer from the root helper (e3-root-helper.sh, as root): $(ls -ld "$HELPER_STATE" 2>&1)"
		tail -15 "$HELPER_STATE/log/helper.log" 2>&1 | while IFS= read -r line; do
			say "godot-e3: helper.log: $line"
		done
		rm -f "$QUEUE/request"
		failed=1
		return 1
	fi
	read -r answer rc <"$HELPER_STATE/$nonce"
	rm -f "$QUEUE/request"
	if [ "$answer" != "$nonce" ]; then
		say "godot-e3: FAIL the root helper's answer is for another request"
		failed=1
		return 1
	fi
	say "godot-e3: the root helper answered $rc"
	return "$rc"
}
as_root() { # <install|uninstall> <file or package>
	if [ "$helper_hello" = 0 ]; then
		helper_ask hello "$$" || return 1
		helper_hello=1
	fi
	if [ "$1" = install ]; then
		# The helper takes the package from the queue, by name.
		local name
		name="$(basename "$2")"
		cp "$2" "$QUEUE/$name" || { say "godot-e3: FAIL cannot copy $2 to the queue"; return 1; }
		helper_ask install "$name"
		local rc=$?
		rm -f "$QUEUE/$name"
		return "$rc"
	fi
	helper_ask "$1" "$2"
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
		ok "$2 installed"
	else
		fail "$2 install"
		return
	fi
	wait_for '[ -x "$APP" ]' 30 && ok "$2 installed program" || fail "$2 no $APP"
	[ -e "$LINK" ] && ok "$2 deskbar entry" || fail "$2 no deskbar entry"
	catattr BEOS:APP_SIG "$APP" 2>&1 | grep -qF "$SIG" && ok "$2 signature" || fail "$2 signature: $(catattr BEOS:APP_SIG "$APP" 2>&1)"

	# Through the roster, by the Deskbar entry, as a click in the menu does.
	rm -f "$GAME_LINE" "$GAME_LOG"
	local before
	before="$(wc -l <"$SYSLOG" 2>/dev/null || echo 0)"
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
	# Stop waiting at once when the loader could not start the game.
	wait_for '[ -s "$GAME_LINE" ] || [ -n "$(tail -n +"$((before + 1))" "$SYSLOG" 2>/dev/null | grep -F runtime_loader | grep -v -E "open file lib(iconv|charset)")" ]' 30
	if loader_errors "$before" "$2"; then
		fail "$2 the loader could not start the game"
	fi
	if [ -s "$GAME_LINE" ]; then
		line="$(cat "$GAME_LINE")"
		say "godot-e3: $2 $line"
		case "$line" in
			*"exe /boot/system/apps/E3 Game/E3 Game pck $3 name E3 Game version 1.2.3"*) ok "$2 game line" ;;
			*) fail "$2 game line" ;;
		esac
	else
		fail "$2 the game wrote no line"
		say "godot-e3: $2 game folder: $(ls -la "$GAME_DATA" 2>&1 | tr '\n' ' ')"
		if [ -f "$GAME_LOG" ]; then
			tail -40 "$GAME_LOG" | while IFS= read -r line; do say "godot-e3: $2 game log: $line"; done
		else
			say "godot-e3: $2 no game log at $GAME_LOG"
		fi
	fi
	wait_for '! roster 2>/dev/null | grep -qF "$SIG"' 30 || fail "$2 game did not quit"
	state "after the $2 game"

	if pkgman_step "$2" uninstall e3_game; then
		ok "$2 removal answered"
	else
		fail "$2 removal"
	fi
	wait_for '[ ! -e "$APP" ] && [ ! -e "$LINK" ]' 30 && ok "$2 removed" || fail "$2 still installed"
}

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

[ "$helper_hello" = 1 ] && helper_ask quit -
rm -rf "$OUT"
rm -f "$QUEUE"/* 2>/dev/null
[ "$failed" = 0 ] && say "godot-e3: done ok" || say "godot-e3: done failed"
exit "$failed"
