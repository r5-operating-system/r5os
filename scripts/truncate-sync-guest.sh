#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check of #5937: files that are cut and written again while another
# thread calls sync(), on NTFS, FAT, ext4 and BFS. In WSL, after the image
# build:
#
#   scripts/build-stability-tests.sh BIN
#   truncate -s 1G ntfs.img fat.img ext4.img bfs.img
#   mkfs.ext4 -q -F ext4.img                (the guest formats the others)
#   TRTEST_ROOT=scripts/truncate-sync-guest.sh \
#   TRTEST_DISKS=ntfs.img:fat.img:ext4.img:bfs.img \
#   TRTEST_EXTRA=BIN/truncate_sync_test \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# The order of the disks matters, and it erases them. It runs as root before
# Sign in. Every result is one line "trtest: 5937 ..." on the serial port, and
# the last one is "trtest: 5937 done". A line with FAIL is an error; a step
# that does not end in 100 seconds says "hangs".

PATH=/boot/system/bin:/bin:$PATH; export PATH
say() { echo "trtest: 5937 $*" > /dev/dprintf 2> /dev/null; }
test=/tmp/truncate_sync_test
cp /boot/home/users/user/truncate_sync_test $test && chmod +x $test || say "FAIL no program"
run() { # name step dir
	$test $2 $3 > /tmp/o.$1 2>&1 &
	p=$!; n=0
	while kill -0 $p 2> /dev/null; do
		sleep 1; n=$((n + 1))
		if [ $n -ge 100 ]; then say "FAIL $1 $2 hangs"; break; fi
	done
	head -12 /tmp/o.$1 | while read -r line; do say "$1 $line"; done
	say "$1 $2 took $n s"
}
i=0
for fs in ntfs fat ext2 bfs; do
	v=/v$fs; mkdir -p $v; dev=/dev/disk/virtual/virtio_block/$i/raw; i=$((i + 1))
	if [ $fs != ext2 ]; then
		mkfs -q -t $fs $dev TRUNC > /tmp/k.txt 2>&1 || say "FAIL mkfs $fs $(tr '\n' ' ' < /tmp/k.txt)"
	fi
	mount -t $fs $dev $v > /tmp/m.txt 2>&1 || dev=
	[ -n "$dev" ] || { say "FAIL $fs not mounted: $(cat /tmp/m.txt)"; continue; }
	say "$fs $dev $(df $v | tail -1)"
	run $fs write $v
	[ $fs = bfs ] && run $fs attr $v
	run $fs times $v
	sync
	unmount $v > /tmp/u.txt 2>&1 || say "FAIL $fs unmount $(cat /tmp/u.txt)"
	mount -t $fs $dev $v > /tmp/m.txt 2>&1 || { say "FAIL $fs again $(cat /tmp/m.txt)"; continue; }
	run $fs check $v
	unmount $v > /dev/null 2>&1 || say "FAIL $fs last unmount"
done
sync
say done
echo "trtest: done" > /dev/dprintf
