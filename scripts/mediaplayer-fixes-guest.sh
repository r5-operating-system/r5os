#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU checks for MediaPlayer: the playlist's total duration line fits its
# text (R5 #2914, Haiku #17893), and the playback keys do not crash an
# empty MediaPlayer (R5 #1784, Haiku #14483, fixed on main already).
# The guest side, run as the signed-in person from the UserBootscript:
#
#   TRTEST_GUEST=scripts/mediaplayer-fixes-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# No sound device is needed. Keys go to the host as "keys QCODE..." lines
# on the serial port. Every result is one line
# "trtest: <pr> PASS|FAIL|INFO <what>" on the serial port and in
# OUT/notes.txt; "trtest: shot <name>" asks for a screendump.

# Under the harness PATH is a shell variable but not exported, so timeout
# found nothing. Exported here; commands under timeout use their full path.
PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
shot() { sleep 3; say "shot $1"; sleep 4; }
result() { say "$*"; note "$*"; }
pass() { result "$1 PASS $2"; }
fail() { result "$1 FAIL $2"; }
info() { result "$1 INFO $2"; }

# hey with a time limit: a window that waits in BAlert::Go() never answers
hh() { timeout 5 /bin/hey "$@"; }
# frame SIGNATURE SPECIFIER...: "left top right bottom" in whole pixels
frame() {
	sig=$1; shift
	hh "$sig" get Frame of "$@" 2> /dev/null \
		| sed -n 's/.*BRect(\([^)]*\)).*/\1/p' | tr -d ',' \
		| sed 's/[a-z]*://g; s/[.][0-9]*//g' | head -1
}
running() { hh -s "$1" count Window > /dev/null 2>&1; }
windows() {
	n=$(hh -o "$1" count Window 2> /dev/null | head -1)
	case "$n" in ''|*[!0-9]*) echo 0;; *) echo "$n";; esac
}
# window_like SIGNATURE TEXT: the first window whose title contains TEXT
window_like() {
	c=$(windows "$1"); i=0
	while [ "$i" -lt "$c" ]; do
		t=$(hh -o "$1" get Title of Window $i 2> /dev/null | head -1)
		case "$t" in *"$2"*) echo $i; return 0;; esac
		i=$((i + 1))
	done
	return 1
}
# win_of SIGNATURE VIEWNAME: the index of the window that has that view
win_of() {
	c=$(windows "$1"); i=0
	while [ "$i" -lt "$c" ]; do
		hh -s "$1" get Frame of View "$2" of Window $i > /dev/null 2>&1 \
			&& { echo $i; return 0; }
		i=$((i + 1))
	done
	return 1
}
quit_app() { hh "$1" quit > /dev/null 2>&1; sleep 2; }
activate() {
	hh "$1" set Active of Window "${2:-0}" to true > /dev/null 2>&1; sleep 1
}

MP=application/x-vnd.Haiku-MediaPlayer
APPS=/boot/system/apps
PR=PR17893

say start
n=0
while [ $n -lt 40 ] && ! hh application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"

# ---- #2914 / Haiku #17893: the playlist's duration line fits its text ----
quit_app $MP
$APPS/MediaPlayer > /dev/null 2>&1 &
sleep 8
mw=$(win_of $MP "seek slider") || mw=0
activate $MP $mw
# Alt is the Command key: File > Playlist (Alt+P)
say "keys alt p"
sleep 4
pw=$(win_of $MP fDuration)
if [ -z "$pw" ]; then
	fail $PR "the playlist window (view fDuration) did not open"
else
	hh $MP set Frame of Window $pw to "BRect(200,150,600,450)" \
		> /dev/null 2>&1
	sleep 2
	d=$(frame $MP View fDuration of Window $pw)
	note "$PR fDuration frame: $d"
	set -- $d
	if [ -z "$4" ]; then
		fail $PR "no frame for fDuration"
	else
		dh=$(($4 - $2))
		info $PR "duration line is $dh px high (was always 14)"
		# The plain font is 12 pt Noto Sans: its line is about 17 px, so
		# the line must have grown past the old fixed 14.
		if [ "$dh" -gt 14 ]; then
			pass $PR "the duration line grew with the font ($dh px)"
		else
			fail $PR "the duration line is still $dh px"
		fi
	fi
	activate $MP $pw
	shot playlist-duration
fi
quit_app $MP

# ---- #1784 / Haiku #14483: playback keys on an empty MediaPlayer ----------
$APPS/MediaPlayer > /dev/null 2>&1 &
sleep 8
mw=$(win_of $MP "seek slider") || mw=0
activate $MP $mw
for k in v x c v b z; do
	say "keys alt $k"; sleep 1
	say "key $k"; sleep 1
done
sleep 3
if running $MP; then
	pass 1784 "an empty MediaPlayer is still running after Alt+V, X, C, B, Z"
else
	fail 1784 "MediaPlayer is gone after the playback keys"
fi
ls /boot/home/users/user/Desktop 2> /dev/null | grep -i "MediaPlayer.*report" \
	&& fail 1784 "a MediaPlayer crash report is on the Desktop"
shot empty-mediaplayer-keys
quit_app $MP

note "end $(date)"
timeout 60 /bin/sync; sleep 5
say done
