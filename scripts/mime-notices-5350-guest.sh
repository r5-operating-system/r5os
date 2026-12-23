#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for #5350 (PR #5430): when a program of an account that is not
# uid 0 registers its own app type and icon (create_app_meta_mime), the
# watchers of that account hear about it at once. Run as the signed-in
# "user" (not uid 0, so the change is made in this program, the path the
# fix is in) from the UserBootscript:
#
#   TRTEST_GUEST=scripts/mime-notices-5350-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# The watcher is FileTypes' "Application types" window: its list watches
# the MIME database and adds a new application type when the notice
# B_MIME_TYPE_CREATED arrives. A copy of StyledEdit with a new signature
# is registered with "mimeset -apps" (create_app_meta_mime). Without the
# fix the type is written but the open list never grows.
# Every result is one line "trtest: 5430 PASS|FAIL|INFO <what>" on the
# serial port and in OUT/notes.txt; "trtest: shot <name>" asks the host
# for a screendump.

# Under the harness PATH is a shell variable but not exported.
PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
out=/boot/home/users/user/trtest-out
h=/boot/home/users/user
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
shot() { sleep 3; say "shot $1"; sleep 4; }
result() { say "$*"; note "$*"; }
pass() { result "5430 PASS $1"; }
fail() { result "5430 FAIL $1"; }
info() { result "5430 INFO $1"; }
hh() { /bin/timeout 5 /bin/hey "$@"; }

FT=application/x-vnd.Haiku-FileTypes
SIG=application/x-vnd.r5-trtest-5430-$(date +%s)
APP=$h/trtest5430
WIN="Application types"

windows() {
	n=$(hh -o "$1" count Window 2> /dev/null | head -1)
	case "$n" in ''|*[!0-9]*) echo 0;; *) echo "$n";; esac
}
# window SIGNATURE TITLE: the index of the first window with that title
window() {
	c=$(windows "$1"); i=0
	while [ "$i" -lt "$c" ]; do
		t=$(hh -o "$1" get Title of Window $i 2> /dev/null | head -1)
		[ "$t" = "$2" ] && { echo $i; return 0; }
		i=$((i + 1))
	done
	return 1
}
# dump_windows SIGNATURE LABEL: every window's title, whether it is hidden
# and the names of its top views, in the notes (as in
# haiku-fixes-input-guest.sh)
dump_windows() {
	c=$(windows "$1"); i=0
	note "$2 $c windows"
	while [ "$i" -lt "$c" ]; do
		t=$(hh -o "$1" get Title of Window $i 2>&1 | head -1)
		hd=$(hh -o "$1" get Hidden of Window $i 2>&1 | head -1)
		k=$(hh -o "$1" count View of Window $i 2>&1 | head -1)
		case "$k" in ''|*[!0-9]*) k=0;; esac
		names=""; j=0
		while [ $j -lt "$k" ] && [ $j -lt 12 ]; do
			names="$names [$(hh -o "$1" get InternalName of View $j of \
				Window $i 2>&1 | head -1)]"
			j=$((j + 1))
		done
		note "$2 window $i '$t' hidden=$hd views:$names"
		i=$((i + 1))
	done
}
# count: the items in the Application types list, or nothing. The window
# is looked up by its title each time; the list view is "listview"
# (ApplicationTypesWindow.cpp), found by name below the window.
count() {
	w=$(window $FT "$WIN") || { echo ""; return; }
	n=$(hh -o $FT count Item of View listview of Window "$w" 2> /dev/null \
		| head -1)
	case "$n" in ''|*[!0-9]*) echo "";; *) echo "$n";; esac
}

say start
note "start $(date) uid $(id -u)"
if [ "$(id -u)" = 0 ]; then
	info "running as uid 0: the change goes through the registrar, not the fixed path"
fi
# The person's own database (default_database_location(),
# distro/user-paths/storage/mime/database_support.cpp): settings/mime_db_changes,
# not BeOS's beos_mime (round 13 looked there).
mime=$(/bin/finddir B_USER_SETTINGS_DIRECTORY 2> /dev/null)/mime_db_changes
info "uid $(id -u), MIME database $mime"

# Wait for the desktop.
k=0
while [ $k -lt 60 ] && ! hh -s application/x-vnd.Be-TRAK count Window \
		> /dev/null 2>&1; do
	sleep 1; k=$((k + 1))
done
sleep 5

# FileTypes is a preference: /boot/system/preferences, not apps (round 12
# started it from apps, so nothing answered).
/boot/system/preferences/FileTypes > /dev/null 2>&1 &
k=0
while [ $k -lt 20 ] && ! hh -s $FT count Window > /dev/null 2>&1; do
	sleep 1; k=$((k + 1))
done
sleep 2
hh -s $FT count Window > /dev/null 2>&1 \
	|| info "FileTypes does not answer hey after $k s"
hh $FT 'opAw' > /dev/null 2>&1
sleep 2
window $FT "$WIN" > /dev/null || info "no window titled '$WIN' after 'opAw'"
dump_windows $FT filetypes
k=0; before=""
while [ $k -lt 20 ]; do
	sleep 1; k=$((k + 1))
	c=$(count)
	# stable: two equal counts in a row
	if [ -n "$c" ] && [ "$c" = "$before" ]; then
		break
	fi
	before=$c
done
if [ -z "$before" ]; then
	fail "the Application types window did not answer (count Item of View listview)"
	dump_windows $FT filetypes-fail
	shot 5430-no-window
	note "end $(date)"
	/bin/timeout 60 /bin/sync; sleep 5
	say done
	exit 0
fi
info "Application types lists $before applications before"
shot 5430-before

# A copy of StyledEdit with its own signature: data and attributes,
# including its icon resources.
rm -f "$APP"
/bin/timeout 30 /bin/copyattr -d /boot/system/apps/StyledEdit "$APP"
[ -f "$APP" ] || fail "copyattr made no copy of /boot/system/apps/StyledEdit"
# copyattr keeps StyledEdit's mode, read-only (0555) from the system
# package, so xres and addattr could not write the copy (rounds 12 and 13).
chmod u+w "$APP"
note "copy mode: $(ls -l "$APP" | awk '{print $1, $3}')"
# The signature lives in the app's resources ('MIMS' 1 "BEOS:APP_SIG");
# BAppFileInfo reads them first and syncs the attribute from them, so both
# get the new value: xres writes StyledEdit's resources into the copy with
# that one resource replaced, addattr then sets the attribute.
/bin/timeout 30 /bin/xres -o "$APP" /boot/system/apps/StyledEdit \
	-a MIMS:1:BEOS:APP_SIG -s "$SIG" > "$out/xres.txt" 2>&1
note "xres ended with $?: $(/bin/xres -l "$APP" 2> /dev/null | grep -i 'APP_SIG' | tr -s ' ')"
note "xres said: $(head -3 "$out/xres.txt" | tr '\n' ' ')"
/bin/timeout 10 /bin/addattr -t mime BEOS:APP_SIG "$SIG" "$APP" \
	> "$out/addattr.txt" 2>&1
note "addattr ended with $?: $(head -3 "$out/addattr.txt" | tr '\n' ' ')"
got=$(/bin/catattr -d BEOS:APP_SIG "$APP" 2> /dev/null)
note "copy $APP signature '$got'"
if [ "$got" != "$SIG" ]; then
	fail "could not give the copy its own signature ($got)"
fi

started=$(date +%s)
/bin/timeout 60 /bin/mimeset -apps "$APP"
info "mimeset -apps ended with $?"
note "after mimeset the signature is '$(/bin/catattr -d BEOS:APP_SIG "$APP" 2> /dev/null)'"

lower=$(echo "$SIG" | tr 'A-Z' 'a-z')
if [ -e "$mime/$lower" ]; then
	pass "the type $SIG is in this account's MIME database"
	note "attributes: $(listattr "$mime/$lower" 2> /dev/null | tr '\n' ' ')"
else
	fail "the type $SIG is not in $mime"
fi

# The list adds a new type 0.2 s after the notice.
k=0; after=$before
while [ $k -lt 10 ]; do
	sleep 1; k=$((k + 1))
	c=$(count)
	[ -n "$c" ] && after=$c
	[ -n "$c" ] && [ "$c" -gt "$before" ] && break
done
waited=$(($(date +%s) - started))
shot 5430-after
if [ "$after" -gt "$before" ]; then
	pass "Application types grew from $before to $after within $waited s, without a restart"
else
	fail "Application types still lists $after applications after $waited s (the notice did not arrive)"
fi

# Control: a fresh window reads the database and must show the type.
w=$(window $FT "$WIN") && hh $FT quit Window "$w" > /dev/null 2>&1
sleep 2
hh $FT 'opAw' > /dev/null 2>&1
sleep 5
fresh=$(count)
info "a new Application types window lists $fresh applications"

hh $FT quit > /dev/null 2>&1
note "end $(date)"
/bin/timeout 60 /bin/sync; sleep 5
say done
