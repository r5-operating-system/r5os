#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check of #6071: a query must not find files that do not match, after
# files were closed and removed at the same time. In WSL, after the image
# build:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_ROOT=scripts/bfs-index-race-guest.sh \
#   TRTEST_EXTRA=BIN/bfs_index_race_test \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# It runs as root before Sign in, and makes a BFS volume of 64 MB in a file.
# Every result is one line "trtest: 6071 ..." on the serial port, and the last
# one is "trtest: 6071 done". A line with FAIL is an error.

PATH=/boot/system/bin:/bin:$PATH
export PATH
say() { echo "trtest: 6071 $*" > /dev/dprintf 2> /dev/null; }

test=/tmp/bfs_index_race_test
cp /boot/home/users/user/bfs_index_race_test $test && chmod +x $test \
	|| say "FAIL no test program"
for run in 1 2 3; do
	$test /tmp > /tmp/6071.txt 2>&1
	code=$?
	head -20 /tmp/6071.txt | while read -r line; do say "$run $line"; done
	[ $code -eq 0 ] || say "FAIL run $run, exit $code"
done
say "done"
echo "trtest: done" > /dev/dprintf 2> /dev/null
