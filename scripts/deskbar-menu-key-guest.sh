#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for Haiku ticket 18783 (R5 #3270): the menu key opens the
# Deskbar menu, and pressing it again closes it. The guest side, run as the
# signed-in person from the UserBootscript:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_GUEST=scripts/deskbar-menu-key-guest.sh \
#   TRTEST_EXTRA=BIN/ui_probe \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# The key is a real key press ("key QCODE" on the serial port, sent with
# QEMU's keyboard). QEMU's "compose" is the PC menu key (scancode e0 5d,
# R5 key 0x68). Whether the menu is open is read from app_server: ui_probe
# (distro/tests/app_server/ui_probe.cpp) lists Deskbar's windows on screen,
# menu windows included; hey's "count Window" leaves menu windows out, and
# screen pictures changed with the clock (rounds 11 and 12). The host takes
# a picture after every step, named by the step: 3270-1-closed,
# 3270-2-first-press, 3270-3-second-press, 3270-4-third-press. Every result
# is one line "trtest: 3270 PASS|FAIL|INFO <what>" on the serial port and
# in OUT/notes.txt.

# Under the harness PATH is a shell variable but not exported.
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
hh() { timeout 5 /bin/hey "$@"; }
P=/boot/home/users/user/ui_probe
chmod +x $P 2> /dev/null
# ui_probe marks itself a background app, so Deskbar does not list it; run
# it once before the first picture so the mark is there
timeout 10 $P windows application/x-vnd.Be-TSKB > /dev/null 2>&1
# shown: how many Deskbar windows are on screen. The notes get all of
# Deskbar's windows, hidden ones too, and its menu tracking threads (a
# "menu_tracking" thread that stays after a close means the menu bar still
# tracks, and StartMenuBar() does nothing).
shown() {
	timeout 10 $P windows $DB all > "$out/3270-windows.txt" 2>&1
	sed 's/^/3270 '"$1"': /' "$out/3270-windows.txt" >> "$out/notes.txt"
	t=$(ps -a Deskbar 2> /dev/null | grep -c menu_tracking)
	echo "3270 $1: menu_tracking threads $t" >> "$out/notes.txt"
	sed -n 's/^visible \([0-9]*\)$/\1/p' "$out/3270-windows.txt"
}

DB=application/x-vnd.Be-TSKB

say start
n=0
while [ $n -lt 40 ] && ! hh $DB get Frame of Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"
shot mk-desktop                      # the host learns the screen size

closed=$(shown closed)
shot 3270-1-closed
if [ -z "$closed" ]; then
	fail 3270 "ui_probe listed no Deskbar windows ($(head -1 $out/3270-windows.txt))"
	say done
	exit 0
fi

# QEMU calls the menu key "compose"; "menu" is tried after it
code=""
for c in compose menu; do
	say "key $c"
	sleep 3
	now=$(shown "after $c")
	if [ -n "$now" ] && [ "$now" -gt "$closed" ]; then
		code=$c
		break
	fi
done
shot 3270-2-first-press
if [ -z "$code" ]; then
	fail 3270 "neither 'compose' nor 'menu' showed a Deskbar menu ($closed windows)"
	say done
	exit 0
fi
info 3270 "the menu key ($code) opened the Deskbar menu ($closed -> $now windows)"

say "key $code"
sleep 3
again=$(shown "second press")
shot 3270-3-second-press
if [ "$again" = "$closed" ]; then
	pass 3270 "pressing the menu key again closes the Deskbar menu ($now -> $again windows)"
else
	fail 3270 "the Deskbar menu is still open after the second press ($again windows, closed $closed)"
	say "key esc"
	sleep 2
fi

# and once more: it opens again, so the key still works after closing
say "key $code"
sleep 3
third=$(shown "third press")
shot 3270-4-third-press
if [ -n "$third" ] && [ "$third" -gt "$closed" ]; then
	pass 3270 "the menu key opens the menu again after closing it ($third windows)"
else
	fail 3270 "the menu key did not open the menu a third time ($third windows)"
	# for the cause: later, and once more
	sleep 5
	late=$(shown "third press, 5 s later")
	info 3270 "5 s after the third press: $late windows"
	say "key $code"
	sleep 3
	fourth=$(shown "fourth press")
	shot 3270-5-fourth-press
	info 3270 "after a fourth press: $fourth windows"
	ps -a Deskbar > "$out/3270-deskbar-threads.txt" 2>&1
fi
say "key esc"
sleep 2
say done
