#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for Haiku ticket 19814 (R5 #3698): one click on the + of a
# spinner raises the value by exactly one, and holding the button repeats
# after a short delay. The guest side, run as the signed-in person from the
# UserBootscript:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_GUEST=scripts/spinner-click-guest.sh \
#   TRTEST_EXTRA=BIN/spinner_click_test \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# spinner_click_test (distro/tests/interface/spinner_click_test.cpp) shows
# one BSpinner at 10, prints where its + button is on the screen and every
# value it reports. The clicks are real mouse clicks through QEMU's tablet
# ("click X Y MS" holds the button MS milliseconds). The first click is
# held 250 ms: longer than the old 200 ms repeat, shorter than the new
# 300 ms delay, so the old spinner steps twice and the fixed one once.
# Pictures: 3698-1-start, 3698-2-slow-click, 3698-3-click, 3698-4-hold.
# Every result is one line "trtest: 3698 PASS|FAIL|INFO <what>" on the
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
T=/boot/home/users/user/spinner_click_test
chmod +x $T 2> /dev/null
LOG=$out/3698-spinner.txt
# value: the last value the spinner reported (10 before the first);
# steps: how many value messages came
value() { v=$(sed -n 's/^value //p' $LOG | tail -1); echo ${v:-10}; }
steps() { grep -c '^value ' $LOG; }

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
while [ $n -lt 20 ] && ! grep -q '^button ' $LOG; do
	sleep 1; n=$((n + 1))
done
set -- $(sed -n 's/^button //p' $LOG)
X=$1
Y=$2
shot 3698-1-start
if [ -z "$Y" ]; then
	fail 3698 "the test window did not report its + button ($(head -1 $LOG))"
	say done
	exit 0
fi
info 3698 "+ button at $X,$Y"

# 1: a click held 250 ms
say "click $X $Y 250"
sleep 3
shot 3698-2-slow-click
v=$(value)
s=$(steps)
if [ "$v" = 11 ] && [ "$s" = 1 ]; then
	pass 3698 "a 250 ms click on + goes from 10 to 11"
else
	fail 3698 "a 250 ms click on + goes from 10 to $v ($s steps)"
fi

# 2: a short click (100 ms) adds one more
before=$(value)
say "click $X $Y"
sleep 3
shot 3698-3-click
v=$(value)
if [ "$v" = $((before + 1)) ]; then
	pass 3698 "a short click on + goes from $before to $v"
else
	fail 3698 "a short click on + goes from $before to $v"
fi

# 3: holding the button about 2 s still repeats
before=$(value)
say "down $X $Y"
sleep 2
say "up $X $Y"
sleep 3
shot 3698-4-hold
v=$(value)
if [ "$v" -ge $((before + 3)) ]; then
	pass 3698 "holding + for about 2 s repeats ($before to $v)"
else
	fail 3698 "holding + for about 2 s does not repeat ($before to $v)"
fi

sed 's/^/3698 log: /' $LOG >> "$out/notes.txt"
say done
