#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Root part of scripts/ether-ioctl-guest.sh, run by a system launch job
# (qemu-stability-tests.py, STAB_ROOT). Waits until net_server has the
# network up, then calls the ethernet ioctls with user buffers
# (distro/tests/kernel/ether_ioctl_test.cpp) and leaves
# /boot/home/ethertest.done for the session script.
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
rm -f /boot/home/ethertest.done
say "root uid $(id -u)"
i=0
while [ "$i" -lt 120 ]; do
	ifconfig 2>/dev/null | grep -q "inet addr: 10\." && break
	sleep 1
	i=$((i + 1))
done
say "network before test: $(ifconfig 2>&1 | grep 'inet addr: 10\.' | head -1)"
/boot/home/stabtests/ether_ioctl_test > /boot/home/ethertest.txt 2>&1
code=$?
while IFS= read -r line; do say "$line"; done < /boot/home/ethertest.txt
say "ether_ioctl_test exit=$code"
echo "$code" > /boot/home/ethertest.done
chmod 644 /boot/home/ethertest.done /boot/home/ethertest.txt
