#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check of #5924: a write into an existing file that stops early must not
# cut off the end of the file. In WSL, after the image build, with BFS_SHELL
# the bfs_shell of the build:
#
#   scripts/build-stability-tests.sh BIN
#   truncate -s 2G bfs.img
#   BFS_SHELL --initialize bfs.img short "block_size 2048"
#   TRTEST_ROOT=scripts/bfs-short-write-guest.sh TRTEST_DISKS=bfs.img \
#   TRTEST_EXTRA=BIN/short_write_test \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#   echo checkfs | BFS_SHELL bfs.img      (every count must be 0)
#
# It runs as root before Sign in. Every result is one line
# "trtest: 5924 PASS|FAIL|INFO <what>" on the serial port, and the last one is
# "trtest: 5924 done". An image from before the fix must print FAIL lines with
# "size 40960, expected 1048576".

PATH=/boot/system/bin:/bin:$PATH
export PATH
volume=/bfs5924
finish() {
	say "done"
	echo "trtest: done" > /dev/dprintf 2> /dev/null
		# (ends qemu-tracker-cleanup.py)
}
say() { echo "trtest: 5924 $*" > /dev/dprintf 2> /dev/null; }
run() {
	"$test" "$1" "$volume" > /tmp/5924.txt 2>&1
	code=$?
	head -40 /tmp/5924.txt | while read -r line; do
		say "$line"
	done
	[ $code -eq 0 ] || say "FAIL $1, exit $code"
}

test=/tmp/short_write_test
cp /boot/home/users/user/short_write_test $test && chmod +x $test \
	|| say "FAIL no test program"
mkdir -p $volume
device=
for raw in $(find /dev/disk/virtual -name raw 2> /dev/null); do
	# The system is a BFS volume too: only the one named "short" is ours.
	mount -t bfs "$raw" $volume > /dev/null 2>&1 || continue
	if df $volume | grep -qw short; then
		device=$raw
		break
	fi
	unmount $volume > /dev/null 2>&1
done
if [ -z "$device" ]; then
	say "FAIL no BFS disk named short could be mounted"
	finish
	exit 1
fi

run write
if unmount $volume && mount -t bfs "$device" $volume; then
	say "INFO mounted again"
	run check
	run signals
	unmount $volume || say "FAIL unmount"
else
	say "FAIL the volume could not be mounted again"
fi
finish
