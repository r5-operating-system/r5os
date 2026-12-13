#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for MediaPlayer quitting while it plays (R5 #3647, Haiku
# #19680): Alt+Q with two files playing must not crash MediaPlayer in
# BHandler::Looper() through a late peak meter event.
# The guest side, run as the signed-in person from the UserBootscript:
#
#   TRTEST_GUEST=scripts/mediaplayer-quit-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# Needs a sound device so the audio producer runs (QEMU: -device intel-hda
# -device hda-duplex). Every result is one line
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


# a WAV of 8 kHz, 8 bit mono silence: wav FILE SECONDS
wav() {
	b=$(($2 * 8000))
	r=$((b + 36))
	# the two sizes as little-endian bytes, through printf's octal escapes
	le() {
		printf "\\$(printf %03o $(($1 & 255)))\\$(printf %03o $((($1 >> 8) & 255)))"
		printf "\\$(printf %03o $((($1 >> 16) & 255)))\\000"
	}
	{ printf 'RIFF'; le $r
		printf 'WAVEfmt \020\000\000\000\001\000\001\000'
		printf '\100\037\000\000\100\037\000\000\001\000\010\000data'; le $b
		head -c $b /dev/zero | tr '\000' '\200'; } > "$1"
}

MP=application/x-vnd.Haiku-MediaPlayer
APPS=/boot/system/apps
PR=PR3647
h=/boot/home/users/user
desk=$h/Desktop

say start
n=0
while [ $n -lt 40 ] && ! hh application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"
info $PR "audio: $(ls /dev/audio/hmulti 2> /dev/null | tr '\n' ' ')"

reports() { ls $desk/*.report 2> /dev/null | grep -c MediaPlayer; }
before=$(reports)
wav $h/trtest-quit-1.wav 20
wav $h/trtest-quit-2.wav 20
quit_app $MP

# Five rounds: two files in two windows, playing, then Alt+Q
round=1
while [ $round -le 5 ]; do
	$APPS/MediaPlayer $h/trtest-quit-1.wav > /dev/null 2>&1 &
	sleep 3
	$APPS/MediaPlayer $h/trtest-quit-2.wav > /dev/null 2>&1 &
	sleep 4
	note "$PR round $round: $(windows $MP) MediaPlayer windows"
	[ $round = 1 ] && shot two-playing
	w=$(win_of $MP "seek slider") || w=0
	activate $MP $w
	say "keys alt q"
	sleep 5
	if running $MP; then
		note "$PR round $round: still running after Alt+Q, quitting with hey"
		quit_app $MP
	fi
	round=$((round + 1))
done

after=$(reports)
info $PR "MediaPlayer crash reports on the Desktop: $before before, $after after"
if [ "$after" -gt "$before" ]; then
	fail $PR "MediaPlayer crashed while quitting during playback"
	r=0
	for f in $desk/*.report; do
		[ -f "$f" ] || continue
		r=$((r + 1))
		cp "$f" "$out/report-$r.txt"
		note "report-$r: $f"
	done
else
	pass $PR "five Alt+Q while two files play, no crash"
fi
grep -i "MediaPlayer.*\(crash\|debug_server\)\|debug_server.*MediaPlayer" \
	/boot/system/var/log/syslog | tail -3 | while read -r l; do note "syslog: $l"; done

note "end $(date)"
timeout 60 /bin/sync; sleep 5
say done
