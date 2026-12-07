#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Root side of scripts/tracker-grid-guest.sh: makes the test disks before
# Sign in. Only root may mount; the guest script runs as the signed-in
# account. Planted by scripts/qemu-tracker-cleanup.py with TRTEST_ROOT and
# run from a system launch job. Each line of /boot/home/mnt/ready says
# "<name> ok" or "<name> failed: <step>". The FAT disk comes after Sign in:
# it is mounted for the person who signed in, with the mount parameters the
# mount_server uses for a USB stick (#4946).
#   TRTEST_ROOT=scripts/tracker-grid-root.sh

m=/boot/home/mnt
mkdir -p $m
rm -f $m/ready $m/ready.tmp

# make <name> <size in KiB> <file system> [mount parameters]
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
	if [ -n "$4" ]; then
		if ! mount -t $3 -p "$4" "$dev" "$dir"; then
			echo "$1 failed: mount $dev -p $4"; return
		fi
		echo "$1 ok $dev ($4, $(ls -ld "$dir" | awk '{print $1, $3}'))"
		return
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
} > $m/ready.tmp 2>&1

# F3: a file on the second disk, found by a query window together with one
# on the boot disk
if grep -q "^vol2 ok" $m/ready.tmp; then
	mkdir -p $m/vol2/home/Desktop
	echo vol2 > $m/vol2/home/Desktop/tz2.txt
	chmod -R 0777 $m/vol2/home
fi
mv $m/ready.tmp $m/ready

# the person who signs in, as the mount_server reads it: the first line of
# Login's session file, an account of uid 1000 or more
(
	session=/boot/system/settings/r5-desktop-session
	k=0
	while [ $k -lt 600 ]; do
		login=$(head -1 $session 2> /dev/null | tr -d ' \r')
		if [ -n "$login" ] && [ "$(id -u "$login" 2> /dev/null || echo 0)" -ge 1000 ]; then
			break
		fi
		login=; sleep 1; k=$((k + 1))
	done
	if [ -z "$login" ]; then
		echo "fat failed: nobody signed in" >> $m/ready
	else
		make fat 16384 fat "uid $(id -u "$login") gid $(id -g "$login")" \
			>> $m/ready 2>&1
	fi
) &
