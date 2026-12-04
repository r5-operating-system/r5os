#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# STAB_GUEST script for qemu-stability-tests.py (kernel audit fixes, Dec
# 2026). Runs in the signed-in session: the non-canonical RIP test, then
# waits for kernel-audit-root.sh and reports the kernel log lines that
# matter. Every line for the host starts with "stab:".
mkdir /tmp/stabtest.lock 2>/dev/null || exit 0
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
say start
sleep 5
say shot desktop

/bin/r5_sysret_test > /tmp/sysret.txt 2>&1
say "r5_sysret_test exit=$?"
while IFS= read -r line; do say "sysret $line"; done < /tmp/sysret.txt

i=0
while [ ! -e /tmp/nvme.done ] && [ "$i" -lt 400 ]; do
	sleep 1
	i=$((i + 1))
done
[ -e /tmp/nvme.done ] || say "nvme FAIL root load did not finish in 400 s"

grep -h -E "msi: vector|msix configured|nvme_disk|timed out|polling mode|vm_init" \
	/var/log/syslog 2>/dev/null | tail -40 | while IFS= read -r line; do
	say "log $line"
done
say shot end
say done
