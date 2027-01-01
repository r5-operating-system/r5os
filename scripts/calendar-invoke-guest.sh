#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for Haiku ticket 19861 (R5 #3726): a double-click on a day of
# the calendar control (BCalendarView, libshared) sends its "day chosen"
# message when the button is released, not on the second press. The guest
# side, run as the signed-in person from the UserBootscript:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_GUEST=scripts/calendar-invoke-guest.sh \
#   TRTEST_EXTRA=BIN/calendar_invoke_test \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# calendar_invoke_test (distro/tests/interface/calendar_invoke_test.cpp) is
# linked with the libshared.a of the build, so it has the same calendar as
# Deskbar's clock and Time. It shows December 2026, prints where a day is
# on the screen, every selection, and every invocation with the mouse
# buttons the app_server has down at that moment. The old calendar is
# invoked on the second press (buttons 1); the fixed one on the release
# (buttons 0). The clicks are real mouse clicks through QEMU's tablet
# ("dclick X Y" is a double-click). Pictures: 3726-1-start,
# 3726-2-click, 3726-3-double-click. Every result is one line
# "trtest: 3726 PASS|FAIL|INFO <what>" on the serial port and in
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
T=/boot/home/users/user/calendar_invoke_test
chmod +x $T 2> /dev/null
LOG=$out/3726-calendar.txt

say start
n=0
while [ $n -lt 40 ] && ! hh application/x-vnd.Be-TSKB get Frame of Window 0 \
		> /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"
shot mk-desktop                      # the host learns the screen size

$T 120 > $LOG 2>&1 &
n=0
while [ $n -lt 20 ] && ! grep -q '^cell ' $LOG; do
	sleep 1; n=$((n + 1))
done
set -- $(sed -n 's/^cell //p' $LOG)
X=$1
Y=$2
shot 3726-1-start
if [ -z "$Y" ]; then
	fail 3726 "the test window did not report a day ($(head -1 $LOG))"
	say done
	exit 0
fi
info 3726 "day cell at $X,$Y"

# 1: one click selects the day and does not invoke
say "click $X $Y"
sleep 3
shot 3726-2-click
day=$(sed -n 's/^selected day //p' $LOG | tail -1)
if [ -n "$day" ] && ! grep -q '^invoked ' $LOG; then
	pass 3726 "one click selects day $day and sends no invocation"
else
	fail 3726 "one click: selected '$day', invocations $(grep -c '^invoked ' $LOG)"
fi

# 2: a double-click on the same day invokes once, after the release
sleep 2
say "dclick $X $Y"
sleep 3
shot 3726-3-double-click
count=$(grep -c '^invoked ' $LOG)
line=$(grep '^invoked ' $LOG | tail -1)
buttons=$(echo "$line" | sed -n 's/.* buttons //p')
if [ "$count" = 1 ] && [ "$buttons" = 0 ]; then
	pass 3726 "a double-click invokes once, after the release ($line)"
elif [ "$count" = 0 ]; then
	fail 3726 "a double-click sent no invocation"
else
	fail 3726 "a double-click: $count invocations, last '$line' (buttons $buttons: still pressed)"
fi

sed 's/^/3726 log: /' $LOG >> "$out/notes.txt"
say done
