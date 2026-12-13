#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for Haiku ticket 18783 (R5 #3270): the menu key opens the
# Deskbar menu, and pressing it again closes it. The guest side, run as the
# signed-in person from the UserBootscript:
#
#   TRTEST_GUEST=scripts/deskbar-menu-key-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# The key is a real key press ("key QCODE" on the serial port, sent with
# QEMU's keyboard, as in scripts/haiku-fixes-input-guest.sh). QEMU's
# "compose" is the PC menu key (scancode e0 5d, R5 key 0x68). Whether the
# menu is open is seen on the screen: hey's "count Window" leaves menu
# windows out (BApplication::CountWindows()), so the screen is saved with
# "screenshot -s" and compared with the closed one (run 1 of round 11
# counted windows and saw no menu). Every result is one line
# "trtest: 3270 PASS|FAIL|INFO <what>" on the serial port and in
# OUT/notes.txt.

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
# grab NAME: the screen (without the pointer) as a PNG, and its checksum
grab() {
	if [ -x /bin/screenshot ]; then
		/bin/screenshot -s "$out/$1.png" > /dev/null 2>&1
	else
		/boot/system/apps/Screenshot -s "$out/$1.png" > /dev/null 2>&1
	fi
	sleep 1
	md5sum "$out/$1.png" 2> /dev/null | cut -d' ' -f1
}
# Deskbar's clock must not change between the pictures: start early in a
# minute
early_in_minute() {
	k=0
	while [ "$(date +%S)" -gt 20 ] && [ $k -lt 70 ]; do
		sleep 1; k=$((k + 1))
	done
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

early_in_minute
closed=$(grab 3270-closed)
note "3270 closed screen $closed"
if [ -z "$closed" ]; then
	fail 3270 "screenshot -s saved no picture"
	say done
	exit 0
fi

# QEMU calls the menu key "compose"; "menu" is tried after it
code=""
for c in compose menu; do
	say "key $c"
	sleep 3
	now=$(grab 3270-open-$c)
	note "3270 after key $c: $now"
	if [ -n "$now" ] && [ "$now" != "$closed" ]; then
		code=$c
		break
	fi
done
if [ -z "$code" ]; then
	fail 3270 "neither 'compose' nor 'menu' changed the screen (no Deskbar menu)"
	say done
	exit 0
fi
info 3270 "the menu key ($code) opened the Deskbar menu (see 3270-open-$code.png)"
shot 3270-menu-open

say "key $code"
sleep 3
again=$(grab 3270-again)
note "3270 after the second press: $again"
shot 3270-menu-again
if [ "$again" = "$closed" ]; then
	pass 3270 "pressing the menu key again closes the Deskbar menu"
elif [ "$again" = "$(md5sum "$out/3270-open-$code.png" | cut -d' ' -f1)" ]; then
	fail 3270 "the Deskbar menu is still open after the second press"
	say "key esc"
	sleep 2
else
	info 3270 "after the second press the screen matches neither picture (clock?)"
	say "key esc"
	sleep 2
fi

# and once more: it opens again, so the key still works after closing
say "key $code"
sleep 3
third=$(grab 3270-third)
if [ -n "$third" ] && [ "$third" != "$closed" ]; then
	pass 3270 "the menu key opens the menu again after closing it"
else
	fail 3270 "the menu key did not open the menu a second time"
fi
say "key esc"
sleep 2
say done
