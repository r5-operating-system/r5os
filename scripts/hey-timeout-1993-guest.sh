#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #1993 (Haiku #15364: hey waits forever on a window that
# does not answer). hey gets an opt-in "-t <seconds>"; without it hey waits
# as before. Run in WSL, after the image build:
#
#   TRTEST_GUEST=scripts/hey-timeout-1993-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# StyledEdit is started and asked for its window frame with -t (answers as
# usual). Then its team is stopped with SIGSTOP, so nothing answers:
#   with "-t 2" hey must print "no reply within 2 seconds" and exit with 2,
#   in well under 10 seconds;
#   without -t hey must still wait (killed by /bin/timeout 5, status 124).
# No keys or mouse from the host.

PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
result() { say "$*"; note "$*"; }
hh() { /bin/timeout 5 /bin/hey "$@"; }
sig=application/x-vnd.Haiku-StyledEdit

say start
n=0
while [ $n -lt 40 ] && ! hh application/x-vnd.Be-TSKB get Frame of Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 5

/boot/system/apps/StyledEdit &
pid=$!
sleep 6

# 1. -t on a window that answers: same output as without -t, status 0
live=$(/bin/timeout 10 /bin/hey -t 3 $sig get Frame of Window 0 2>&1)
rc=$?
note "live, -t 3: status $rc: $live"
case "$live" in
	*BRect*) [ $rc -eq 0 ] && result "1993 PASS -t on an answering window: status 0, frame returned" \
		|| result "1993 FAIL -t on an answering window: status $rc";;
	*) result "1993 FAIL -t on an answering window gave no frame (status $rc)";;
esac

kill -STOP $pid
sleep 1

# 2. -t 2 on a stopped team: the timeout line, status 2
t0=$(/bin/date +%s)
stopped=$(/bin/timeout 10 /bin/hey -t 2 $sig get Frame of Window 0 2>&1)
rc=$?
t1=$(/bin/date +%s)
note "stopped, -t 2: status $rc after $((t1 - t0)) s: $stopped"
case "$stopped" in
	*"no reply within 2 seconds"*)
		if [ $rc -eq 2 ]; then
			result "1993 PASS -t 2 on a stopped app: timeout line, status 2, after $((t1 - t0)) s"
		else
			result "1993 FAIL -t 2 on a stopped app: timeout line but status $rc"
		fi;;
	*) result "1993 FAIL -t 2 on a stopped app: status $rc after $((t1 - t0)) s, no timeout line";;
esac

# 3. without -t: unchanged, hey still waits (timeout kills it: 124)
/bin/timeout 5 /bin/hey $sig get Frame of Window 0 > /dev/null 2>&1
rc=$?
if [ $rc -eq 124 ]; then
	result "1993 PASS without -t hey still waits (status 124 from timeout)"
else
	result "1993 FAIL without -t hey returned status $rc (expected to wait)"
fi

kill -CONT $pid
sleep 1
hh $sig quit > /dev/null 2>&1
sleep 1
kill $pid 2> /dev/null
sync
say done
