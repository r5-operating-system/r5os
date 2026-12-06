#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Who owns a USB stick (#4946), the side of the person who signed in.
# scripts/qemu-mount-owner.py plants this as /boot/home/mouser and starts it
# from the UserBootscript. It says who signed in, then does the file work the
# root side asks for (/tmp/mo-req names a stick) in this session.
mkdir /tmp/mouser.lock 2> /dev/null || exit 0
say() { echo "mo: $*" > /dev/dprintf 2> /dev/null; }
say "session: $(id)"
id -un > /tmp/mo-name.tmp && mv /tmp/mo-name.tmp /tmp/mo-name
id -u > /tmp/mo-uid.tmp && mv /tmp/mo-uid.tmp /tmp/mo-uid
n=0
while [ $n -lt 1500 ]; do
	if [ -s /tmp/mo-req ] && [ ! -e /tmp/mo-res ]; then
		stick=$(cat /tmp/mo-req)
		sh /tmp/moops "$stick" > /tmp/mo-res.tmp 2>&1
		mv /tmp/mo-res.tmp /tmp/mo-res
	fi
	sleep 1
	n=$((n + 1))
done
