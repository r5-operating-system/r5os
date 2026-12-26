#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check of #6075: what was written to a file that is open with O_SYNC or
# O_DSYNC is there after a crash. In WSL, after the image build:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_ROOT=scripts/bfs-sync-write-guest.sh \
#   TRTEST_EXTRA=BIN/bfs_fdatasync_test \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# It runs as root before Sign in. The test mounts a BFS volume in a file,
# copies that file while it is mounted, and looks at the copy: that is what a
# crash leaves. Every result is one line "trtest: 6075 ..." on the serial port,
# and the last one is "trtest: 6075 done". A line with FAIL is an error.

PATH=/boot/system/bin:/bin:$PATH
export PATH
say() { echo "trtest: 6075 $*" > /dev/dprintf 2> /dev/null; }

test=/tmp/bfs_fdatasync_test
cp /boot/home/users/user/bfs_fdatasync_test $test && chmod +x $test \
	|| say "FAIL no test program"
$test > /tmp/6075.txt 2>&1
code=$?
head -30 /tmp/6075.txt | while read -r line; do say "$line"; done
[ $code -eq 0 ] || say "FAIL exit $code"
say "done"
echo "trtest: done" > /dev/dprintf 2> /dev/null
