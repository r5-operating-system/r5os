#!/bin/sh
# SPDX-FileCopyrightText: 2027 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check of #5929, point 1: making a file shorter while other threads read
# it through mmap() must not stand still. In WSL, after the image build:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_ROOT=scripts/mapped-shrink-guest.sh \
#   TRTEST_EXTRA=BIN/mapped_shrink_test \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# It runs as root before Sign in. Every result is one line "trtest: 5929 ..."
# on the serial port. A line with FAIL is an error, and after "stands still"
# nothing else follows from that run.

PATH=/boot/system/bin:/bin:$PATH
export PATH
say() { echo "trtest: 5929 $*" > /dev/dprintf 2> /dev/null; }

test=/tmp/mapped_shrink_test
cp /boot/home/users/user/mapped_shrink_test $test && chmod +x $test \
	|| say "FAIL no test program"

# On the disk R5 started from, which is BFS. The program writes straight to the
# log: when it stands still it has the journal locked, so no file can be written.
# It looks for that itself, and says so after 15 seconds.
$test /boot/system/var/mapped-shrink 30 > /dev/dprintf 2>&1 &
pid=$!
count=0
while kill -0 $pid 2> /dev/null; do
	if [ $count -ge 60 ]; then
		say "FAIL the test did not end"
		break
	fi
	sleep 1
	count=$((count + 1))
done
say "done"
echo "trtest: done" > /dev/dprintf 2> /dev/null
