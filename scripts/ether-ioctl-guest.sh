#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Planted as /boot/home/users/user/stabtest by scripts/qemu-stability-tests.py
# (STAB_GUEST). Runs in the signed-in session. Waits for
# scripts/ether-ioctl-root.sh, then checks that the network still works.
# Every line for the host starts with "stab:".
mkdir /tmp/stabtest.lock 2>/dev/null || exit 0
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
say start
i=0
while [ ! -f /boot/home/users/user/ethertest.done ] && [ "$i" -lt 300 ]; do
	sleep 1
	i=$((i + 1))
done
if [ -f /boot/home/users/user/ethertest.done ]; then
	say "root test finished, exit $(cat /boot/home/users/user/ethertest.done)"
else
	say "root test FAIL: no result after 300 s"
fi
# The session's own copy of the test: a standard account may not open the
# device; that is a refusal, not a fault.
/boot/home/users/user/stabtests/ether_ioctl_test 2>&1 | while IFS= read -r line; do
	say "user $line"
done
say "network after: $(ifconfig 2>&1 | grep 'inet addr: 10\.' | head -1)"
if ping -c 3 10.0.2.2 > /boot/home/users/user/ping.txt 2>&1; then
	say "ping 10.0.2.2 ok: $(grep -c 'bytes from' /boot/home/users/user/ping.txt) replies"
else
	say "ping 10.0.2.2 FAIL: $(tail -2 /boot/home/users/user/ping.txt | tr '\n' ' ')"
fi
say done
