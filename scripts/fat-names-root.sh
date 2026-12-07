#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Root side of scripts/fat-names-guest.sh (#4949, #4950). Only root may mount.
# After Sign in it makes a FAT disk and mounts it for the person who signed
# in, with the mount parameters the mount_server uses for a USB stick
# ("uid N gid G", #4946). Then it does what the guest asks in
# /boot/home/mnt/request: "remount" (unmount, then mount again) or
# "unmount". It answers in /boot/home/mnt/answer.
#   TRTEST_GUEST=scripts/fat-names-guest.sh \
#   TRTEST_ROOT=scripts/fat-names-root.sh TRTEST_EXTRA=/path/to/fatrn \
#   scripts/qemu-tracker-cleanup.py IMAGE OUT

m=/boot/home/mnt
img=/boot/home/mnt-fat.img
dir=$m/fat
mkdir -p $m "$dir"
rm -f $m/ready $m/request $m/answer

# the person who signs in: the first line of Login's session file, an
# account of uid 1000 or more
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
	echo "fat failed: nobody signed in" > $m/ready
	exit 1
fi
owner="uid $(id -u "$login") gid $(id -g "$login")"

dd if=/dev/zero of="$img" bs=1024 count=16384 2> /dev/null
dev=$(diskimage register "$img" 2>&1 | sed -n 's/.*\(\/dev\/[^ "]*\).*/\1/p' | head -1)
if [ -z "$dev" ]; then
	echo "fat failed: register" > $m/ready
	exit 1
fi
if ! mkfs -t fat -q "$dev" FATNAMES > /dev/null 2>&1; then
	echo "fat failed: mkfs $dev" > $m/ready
	exit 1
fi
if ! mount -t fat -p "$owner" "$dev" "$dir"; then
	echo "fat failed: mount $dev -p $owner" > $m/ready
	exit 1
fi
echo "fat ok $dev ($owner, $(ls -ld "$dir" | awk '{print $1, $3}'))" > $m/ready

while true; do
	if [ -f $m/request ]; then
		what=$(cat $m/request)
		rm -f $m/request
		case "$what" in
		remount)
			unmount "$dir" && mount -t fat -p "$owner" "$dev" "$dir" \
				&& echo "remount ok" > $m/answer.tmp \
				|| echo "remount failed" > $m/answer.tmp
			;;
		unmount)
			unmount "$dir" && echo "unmount ok" > $m/answer.tmp \
				|| echo "unmount failed" > $m/answer.tmp
			sync
			;;
		*)
			echo "unknown $what" > $m/answer.tmp
			;;
		esac
		mv $m/answer.tmp $m/answer
		[ "$what" = unmount ] && exit 0
	fi
	sleep 1
done
