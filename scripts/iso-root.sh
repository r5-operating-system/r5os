#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The root side of scripts/iso-guest.sh, from a system launch job
# (TRTEST_ROOT of scripts/qemu-tracker-cleanup.py). It tries an opened disk
# image as someone else: uid and gid 2001, which no person on the image has,
# through "iso-test-tool as". The guest asks by writing /tmp/iso-req (the
# mount point); the answer is /tmp/iso-res.
cp /boot/home/users/user/iso-test-tool /tmp/iso-test-tool
chmod 755 /tmp/iso-test-tool
n=0
while [ $n -lt 2400 ]; do
	if [ -f /tmp/iso-req ]; then
		mp=$(cat /tmp/iso-req)
		rm -f /tmp/iso-req
		/tmp/iso-test-tool as 2001 2001 "$mp" "$mp/readme.txt" \
			> /tmp/iso-res.tmp 2>&1
		chmod 644 /tmp/iso-res.tmp
		mv /tmp/iso-res.tmp /tmp/iso-res
	fi
	sleep 1
	n=$((n + 1))
done
