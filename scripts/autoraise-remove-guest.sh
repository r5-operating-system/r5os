#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for Haiku ticket 16613 (R5 #2461): "Remove from tray" of an
# active AutoRaise no longer crashes Deskbar. The guest side, run as the
# signed-in person from the UserBootscript:
#
#   TRTEST_GUEST=scripts/autoraise-remove-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# AutoRaise is put in the tray, made active, and the real pointer is moved
# from one window to another ("move X Y" on the serial port), so AutoRaise
# starts a thread that waits the raise delay (0.5 s). Right away the item
# gets "Remove from tray" (the menu item's message, sent with hey to the
# AutoRaise view). Deskbar crashed when it unloaded AutoRaise while such a
# thread waited. Four rounds: two with AutoRaise added as a tray add-on
# (no argument, the menu's way) and two with --deskbar (Deskbar loads the
# replicant from its archive and unloads it when it is removed, the case
# the fix is for). Every result is one line
# "trtest: 2461 PASS|FAIL|INFO <what>" on the serial port and in
# OUT/notes.txt.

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
pass() { result "$1 PASS $2"; }
fail() { result "$1 FAIL $2"; }
info() { result "$1 INFO $2"; }
hh() { timeout 5 /bin/hey "$@"; }
frame() {
	sig=$1; shift
	hh "$sig" get Frame of "$@" 2> /dev/null \
		| sed -n 's/.*BRect(\([^)]*\)).*/\1/p' | tr -d ',' \
		| sed 's/[a-z]*://g; s/[.][0-9]*//g' | head -1
}
windows() {
	n=$(hh -o "$1" count Window 2> /dev/null | head -1)
	case "$n" in ''|*[!0-9]*) echo 0;; *) echo "$n";; esac
}
win_of() {
	c=$(windows "$1"); i=0
	while [ "$i" -lt "$c" ]; do
		hh -s "$1" get Frame of View "$2" of Window $i > /dev/null 2>&1 \
			&& { echo $i; return 0; }
		i=$((i + 1))
	done
	return 1
}
# middle "left top right bottom": "x y" in the middle
middle() { [ -n "$4" ] && echo "$((($1 + $3) / 2)) $((($2 + $4) / 2))"; }
deskbar_team() {
	ps 2> /dev/null | grep -m1 '/Deskbar' | awk '{ print $2 }'
}

DB=application/x-vnd.Be-TSKB
SE=application/x-vnd.Haiku-StyledEdit

say start
n=0
while [ $n -lt 40 ] && ! hh $DB get Frame of Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"
shot ar-desktop                      # the host learns the screen size

if [ ! -x /boot/system/apps/AutoRaise ]; then
	fail 2461 "AutoRaise is not in the image"
	say done
	exit 0
fi

# A window to move the pointer into, away from Deskbar
echo "AutoRaise check" > $h/autoraise.txt
/boot/system/apps/StyledEdit $h/autoraise.txt > /dev/null 2>&1 &
sleep 6
se=$(middle $(frame $SE Window 0))
team=$(deskbar_team)
note "2461 Deskbar team $team, StyledEdit middle '$se'"

good=0
round=0
for how in "" "" --deskbar --deskbar; do
	round=$((round + 1))
	/boot/system/apps/AutoRaise $how > /dev/null 2>&1 &
	sleep 6
	w=$(win_of $DB AutoRaise)
	if [ -z "$w" ]; then
		fail 2461 "round $round: AutoRaise is not in the tray"
		break
	fi
	bar=$(middle $(frame $DB Window $w))
	hh $DB 'arSA' View AutoRaise of Window $w > /dev/null 2>&1
	sleep 1
	[ $round = 1 ] && shot 2461-autoraise-active
	# pointer into the document window, then onto Deskbar: each new window
	# under the pointer starts a thread that raises it after 0.5 s
	[ -n "$se" ] && say "move $se"
	sleep 1
	say "move $bar"
	sleep 0.3
	hh $DB 'zRFT' View AutoRaise of Window $w > /dev/null 2>&1
	sleep 4
	now=$(deskbar_team)
	gone=yes
	[ -n "$(win_of $DB AutoRaise)" ] && gone=no
	note "2461 round $round (AutoRaise $how): Deskbar team $now, AutoRaise removed: $gone"
	if [ -n "$team" ] && [ "$now" = "$team" ] && [ $gone = yes ]; then
		good=$((good + 1))
	else
		fail 2461 "round $round (AutoRaise $how): Deskbar team $team -> '$now', removed $gone"
		break
	fi
done
reports=$(ls $h/Desktop 2> /dev/null | grep -c -i 'Deskbar.*report')
note "2461 Deskbar crash reports on the Desktop: $reports"
if [ $good = 4 ] && [ "$reports" = 0 ]; then
	pass 2461 "Remove from tray of an active AutoRaise, 4 times, Deskbar kept running"
elif [ $good = 4 ]; then
	fail 2461 "Deskbar kept its team, but there are $reports Deskbar crash reports"
fi
shot 2461-after

hh $SE quit > /dev/null 2>&1
say done
