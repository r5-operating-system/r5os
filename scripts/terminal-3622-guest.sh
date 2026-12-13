#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #3622 (Haiku #19618: in Terminal, closing the first tab
# while it is the active one of two left an empty strip at the bottom).
# Run in WSL, after the image build:
#
#   TRTEST_GUEST=scripts/terminal-3622-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# A Terminal with one tab: the height of its "scrollView" (the tab's view)
# is noted. Command+T opens a second tab, Command+1 goes back to the first,
# Command+W closes it. With one tab again, the tab bar is gone, and the
# view must have its old height: PASS when it differs by at most a pixel.
# Keys go to the host as "keys" lines on the serial port.

PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
result() { say "$*"; note "$*"; }
hh() { /bin/timeout 5 /bin/hey "$@"; }
term=application/x-vnd.Haiku-Terminal
# rect SPECIFIER...: "left top right bottom" of a frame, whole pixels
rect() {
	hh $term get Frame of "$@" 2> /dev/null \
		| sed -n 's/.*BRect(\([^)]*\)).*/\1/p' | tr -d ',' \
		| sed 's/[a-z]*://g; s/[.][0-9]*//g' | head -1
}
height() { set -- $1; [ -n "$4" ] && echo $(( $4 - $2 )); }

say start
n=0
while [ $n -lt 40 ] && ! hh application/x-vnd.Be-TSKB get Frame of Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 5

/boot/system/apps/Terminal -t r5-3622 &
sleep 6
win=""
i=0
while [ $i -lt 8 ]; do
	title=$(hh -o $term get Title of Window $i 2> /dev/null | head -1)
	case "$title" in *r5-3622*) win=$i; break;; esac
	i=$((i + 1))
done
if [ -z "$win" ]; then
	count=$(hh -o $term count Window 2> /dev/null | head -1)
	case "$count" in ''|*[!0-9]*|0) ;; *) win=$((count - 1));; esac
	note "no window titled r5-3622; window count $count, using $win"
fi
frame=""
[ -n "$win" ] && frame=$(rect Window $win)
set -- $frame
if [ -z "$4" ]; then
	result "3622 FAIL no Terminal window"
	say done
	exit 0
fi
cx=$(( ($1 + $3) / 2 )); cy=$(( ($2 + $4) / 2 ))
before=$(rect View scrollView of Window $win)
note "window $win frame $frame; one tab, scrollView $before"

say "click $cx $cy"	# focus
sleep 2
say "keys alt t"	# new tab, now the active one
sleep 3
say "keys alt 1"	# back to the first tab
sleep 2
say "shot 3622-two-tabs"
sleep 4
say "keys alt w"	# close the active (first) tab
sleep 3
say "shot 3622-one-tab"
sleep 4

after=$(rect View scrollView of Window $win)
note "after closing the first tab: window $(rect Window $win), scrollView $after"
hb=$(height "$before"); ha=$(height "$after")
if [ -z "$hb" ] || [ -z "$ha" ]; then
	result "3622 FAIL no scrollView frame (before '$before', after '$after')"
else
	d=$(( ha - hb )); [ $d -lt 0 ] && d=$(( -d ))
	if [ $d -le 1 ]; then
		result "3622 PASS after closing the first tab the view is $ha high, as before ($hb)"
	else
		result "3622 FAIL after closing the first tab the view is $ha high, before $hb (empty strip)"
	fi
fi

hh $term quit > /dev/null 2>&1
sync
say done
