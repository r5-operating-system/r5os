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
# QEMU's keyboard, as in scripts/haiku-fixes-input-guest.sh). An open menu
# is a shown window of Deskbar's team, so the check counts them with hey.
# Every result is one line "trtest: 3270 PASS|FAIL|INFO <what>" on the
# serial port and in OUT/notes.txt.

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
windows() {
	n=$(hh -o "$1" count Window 2> /dev/null | head -1)
	case "$n" in ''|*[!0-9]*) echo 0;; *) echo "$n";; esac
}
# visible SIGNATURE: how many of its windows are shown
visible() {
	c=$(windows "$1"); i=0; v=0
	while [ "$i" -lt "$c" ]; do
		[ "$(hh -o "$1" get Hidden of Window $i 2> /dev/null)" = false ] \
			&& v=$((v + 1))
		i=$((i + 1))
	done
	echo $v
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

closed=$(visible $DB)
note "3270 Deskbar windows shown, menu closed: $closed"

# QEMU names the menu key "menu" on some keyboards and "compose" on others;
# the first one that opens the Deskbar menu is used.
code=""
for c in menu compose; do
	say "key $c"
	sleep 3
	if [ "$(visible $DB)" -gt "$closed" ]; then
		code=$c
		break
	fi
done
if [ -z "$code" ]; then
	fail 3270 "neither 'menu' nor 'compose' opened the Deskbar menu"
	say done
	exit 0
fi
info 3270 "the menu key ($code) opened the Deskbar menu: $(visible $DB) shown"
shot 3270-menu-open

say "key $code"
sleep 3
now=$(visible $DB)
shot 3270-menu-again
if [ "$now" -le "$closed" ]; then
	pass 3270 "pressing the menu key again closes the Deskbar menu"
else
	fail 3270 "the Deskbar menu is still open after the second press ($now shown)"
	say "key esc"
	sleep 2
fi

# and once more: it opens again, so the key still works after closing
say "key $code"
sleep 3
if [ "$(visible $DB)" -gt "$closed" ]; then
	pass 3270 "the menu key opens the menu again after closing it"
else
	fail 3270 "the menu key did not open the menu a second time"
fi
say "key esc"
sleep 2
say done
