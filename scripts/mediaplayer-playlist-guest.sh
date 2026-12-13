#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for MediaPlayer's playlist rows with a large font (R5 #2918,
# Haiku #17894): the text of a row, descenders too, stays inside the row,
# so scrolling leaves no pieces of it behind.
# The guest side, run as the signed-in person from the UserBootscript:
#
#   TRTEST_GUEST=scripts/mediaplayer-playlist-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# No sound device is needed. The plain font is set to 24 on Settings'
# Fonts page and put back at the end. Keys go to the host as "key"/"keys"
# lines. Every result is one line "trtest: <pr> PASS|FAIL|INFO <what>" on
# the serial port and in OUT/notes.txt; "trtest: shot <name>" asks for a
# screendump. The rows are judged on the screenshots.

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
ST=application/x-vnd.R5OS-Settings
APPS=/boot/system/apps
PREFS=/boot/system/preferences
PR=PR2918
h=/boot/home/users/user

say start
n=0
while [ $n -lt 40 ] && ! hh application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"

# plain font size: on the Fonts page of Settings
set_plain() {
	hh $ST set Value of View "font size" of View plain of Window $aw \
		to $1 > /dev/null 2>&1
	hh $ST 'size' View plain of Window $aw > /dev/null 2>&1
	sleep 4
}
quit_app $ST
$PREFS/Settings --page fonts > /dev/null 2>&1 &
sleep 8
aw=$(win_of $ST plain) || aw=0
old=$(hh -o $ST get Value of View "font size" of View plain of Window $aw)
case "$old" in ''|*[!0-9]*) old=12;; esac
set_plain 24
now=$(hh -o $ST get Value of View "font size" of View plain of Window $aw)
info $PR "plain font size $old, now $now"

# 30 short files whose names have descenders, in one playlist
d=$h/trtest-playlist
mkdir -p $d
i=1; files=""
while [ $i -le 30 ]; do
	f=$d/$(printf "gypsy jig %02d.wav" $i)
	wav "$f" 1
	files="$files|$f"
	i=$((i + 1))
done
quit_app $MP
IFS='|'; set -- ${files#|}; unset IFS
$APPS/MediaPlayer "$@" > /dev/null 2>&1 &
sleep 10
mw=$(win_of $MP "seek slider") || mw=0
activate $MP $mw
say "keys alt p"
sleep 4
pw=$(win_of $MP fDuration)
if [ -z "$pw" ]; then
	fail $PR "the playlist window did not open"
else
	hh $MP set Frame of Window $pw to "BRect(150,100,650,500)" \
		> /dev/null 2>&1
	activate $MP $pw
	sleep 2
	info $PR "playlist window $pw"
	shot playlist-24pt-top
	# scroll down and back up a row at a time, as in the report: about 11
	# rows fit, so 25 rows down scrolls the list
	k=0
	while [ $k -lt 25 ]; do say "key down"; sleep 0.4; k=$((k + 1)); done
	shot playlist-24pt-scrolled
	k=0
	while [ $k -lt 25 ]; do say "key up"; sleep 0.4; k=$((k + 1)); done
	shot playlist-24pt-back
	info $PR "check the three shots: the descenders of g, y, p and j stay inside their row and no row shows pieces of another"
fi
quit_app $MP

set_plain $old
info $PR "plain font size back to $(hh -o $ST get Value of View "font size" \
	of View plain of Window $aw)"
quit_app $ST
rm -rf $d

note "end $(date)"
timeout 60 /bin/sync; sleep 5
say done
