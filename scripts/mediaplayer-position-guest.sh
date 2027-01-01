#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for MediaPlayer's saved position (R5 #2877, Haiku #17762): a
# file that played to its end opens at the start next time, also when its
# saved position is the end (from an older MediaPlayer).
# The guest side, run as the signed-in person from the UserBootscript:
#
#   TRTEST_GUEST=scripts/mediaplayer-position-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# Needs a sound device so the file really plays (QEMU: -device intel-hda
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

# frame attribute of a file, empty when it has none
saved_frame() { catattr Media:Frame "$1" 2> /dev/null | sed 's/.*: *//' | tr -dc '0-9-'; }
# position SIGNATURE WINDOW: the playing position in whole seconds
# Position is MainWin's own scripting property (index 10, an int64 in
# microseconds). Round 11 read nothing: asked up to three times, and the
# raw answer goes to the notes when no number comes back.
position() {
	t=0
	while [ $t -lt 3 ]; do
		# hey -o prints nothing for an int64 (round 12), so the number
		# is taken from the full reply: "result" (B_INT64_TYPE) : N (0x...)
		raw=$(hh $MP get Position of Window "$1" 2>&1 | head -3 | tr '\n' ' ')
		p=$(echo "$raw" | sed -n 's/.*B_INT64_TYPE) *: *\([0-9]*\).*/\1/p')
		[ -n "$p" ] && { echo $((p / 1000000)); return 0; }
		note "$PR no position from window $1: $raw"
		sleep 2; t=$((t + 1))
	done
	return 1
}
# player_window: the window with the seek slider, waited for up to 10 s
player_window() {
	t=0
	while [ $t -lt 10 ]; do
		win_of $MP "seek slider" && return 0
		sleep 1; t=$((t + 1))
	done
	return 1
}
# titles: every MediaPlayer window title, to see an error alert in the notes
titles() {
	c=$(windows $MP); i=0; all=""
	while [ "$i" -lt "$c" ]; do
		all="$all [$(hh -o $MP get Title of Window $i 2> /dev/null | head -1)]"
		i=$((i + 1))
	done
	echo "$all"
}

MP=application/x-vnd.Haiku-MediaPlayer
APPS=/boot/system/apps
PR=5412
h=/boot/home/users/user

say start
n=0
while [ $n -lt 40 ] && ! hh application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"
info $PR "audio: $(ls /dev/audio/hmulti 2> /dev/null | tr '\n' ' ')"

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

# 1. A 3 s file played to its end and closed: saved position 0
f1=$h/trtest-end.wav
wav $f1 3
quit_app $MP
$APPS/MediaPlayer $f1 > /dev/null 2>&1 &
sleep 10
w=$(win_of $MP "seek slider") || w=0
note "$PR after playing: position $(position $w) s, title $(hh -o $MP get \
	Title of Window $w 2> /dev/null | head -1)"
quit_app $MP
s1=$(saved_frame $f1)
info $PR "saved position after playing to the end: '$s1'"
if [ -z "$s1" ] || [ "$s1" = 0 ]; then
	pass $PR "a file played to its end saves the start ($s1)"
else
	fail $PR "a file played to its end saves frame $s1"
fi

# 2. An 8 s file whose saved position is its end (200 frames at 25 fps)
f2=$h/trtest-saved-end.wav
wav $f2 8
addattr -t int64 Media:Frame 199 $f2
$APPS/MediaPlayer $f2 > /dev/null 2>&1 &
sleep 2
w=$(player_window) || w=""
sleep 2
note "$PR windows: $(titles)"
p=""
[ -n "$w" ] && p=$(position $w)
info $PR "position about 4 s after opening a file saved at its end: '$p' s (player window '$w')"
shot opened-from-start
# from the start it is about 2 to 4 s in; resumed at the end it is at 8
if [ -z "$w" ]; then
	fail $PR "no player window with a seek slider"
elif [ -z "$p" ]; then
	fail $PR "the player window gave no position (see the notes)"
elif [ "$p" -lt 7 ]; then
	pass $PR "a file saved at its end starts from the beginning ($p s)"
else
	fail $PR "a file saved at its end opened at $p s"
fi
quit_app $MP

note "end $(date)"
timeout 60 /bin/sync; sleep 5
say done
