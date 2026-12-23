#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check of the clock sync while the computer runs (issue #5668), over
# two starts of one disk. QEMU needs a network that reaches a time server.
#
#   TRTEST_GUEST=scripts/clock-sync-guest.sh \
#     TRTEST_ROOT=scripts/clock-sync-root.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT1
#   ... the same again with OUT1/tracker.image as IMAGE, and OUT2.
#
# The work is in clock-sync-root.sh, because only root may set the clock and
# switch the network off. This half waits until that is done. Every result is
# one line "trtest: clock PASS|FAIL|INFO <what>" on the serial port.

PATH=/boot/system/bin:/bin:$PATH
export PATH
out=$(finddir B_USER_DIRECTORY)/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }

i=0
while [ ! -e /var/tmp/r5-clock-done ] && [ $i -lt 500 ]; do
	sleep 1
	i=$((i + 1))
done
[ $i -lt 500 ] || say "clock FAIL the root half did not finish"
cp /var/tmp/r5-clock-notes "$out/notes.txt"
say "done"
