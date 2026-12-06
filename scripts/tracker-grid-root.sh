#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Root side of scripts/tracker-grid-guest.sh: makes the test disks before
# Sign in. Only root may mount; the guest script runs as the signed-in
# account. Planted by scripts/qemu-tracker-cleanup.py with TRTEST_ROOT and
# run from a system launch job. Each line of /boot/home/mnt/ready says
# "<name> ok" or "<name> failed: <step>".
#   TRTEST_ROOT=scripts/tracker-grid-root.sh

m=/boot/home/mnt
mkdir -p $m
rm -f $m/ready $m/ready.tmp

# make <name> <size in KiB> <file system>
make() {
	img=/boot/home/mnt-$1.img
	dir=$m/$1
	mkdir -p "$dir"
	dd if=/dev/zero of="$img" bs=1024 count=$2 2> /dev/null
	dev=$(diskimage register "$img" 2>&1 \
		| sed -n 's/.*\(\/dev\/[^ "]*\).*/\1/p' | head -1)
	if [ -z "$dev" ]; then
		echo "$1 failed: register"; return
	fi
	if ! mkfs -t $3 -q "$dev" $1 > /dev/null 2>&1; then
		echo "$1 failed: mkfs $dev"; return
	fi
	if ! mount -t $3 "$dev" "$dir"; then
		echo "$1 failed: mount $dev"; return
	fi
	# the signed-in account writes there
	chmod 0777 "$dir"
	echo "$1 ok $dev"
}

{
	make small 4096 bfs
	make vol2 32768 bfs
	make fat 16384 fat
} > $m/ready.tmp 2>&1

# F3: a file on the second disk, found by a query window together with one
# on the boot disk
if grep -q "^vol2 ok" $m/ready.tmp; then
	mkdir -p $m/vol2/home/Desktop
	echo vol2 > $m/vol2/home/Desktop/tz2.txt
	chmod -R 0777 $m/vol2/home
fi
# A FAT volume belongs to the account that mounted it, with no write for
# others: the signed-in account cannot write to this one
if grep -q "^fat ok" $m/ready.tmp \
		&& ! touch $m/fat/.probe 2> /dev/null; then
	echo "fat note: root cannot write" >> $m/ready.tmp
fi
rm -f $m/fat/.probe
mv $m/ready.tmp $m/ready
