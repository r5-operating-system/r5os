#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# STAB_ROOT script for qemu-stability-tests.py (kernel audit fixes, Dec 2026).
# Runs as root once the volumes are mounted. Loads the emulated NVMe disk
# (STAB_NVME) with reads and writes from several threads while CPU burners
# give the scheduler a reason to move interrupts. Every line for the host
# starts with "stab:". Writes /tmp/nvme.done at the end.
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
D=/dev/disk/nvme/0/raw
say "nvme root start: $(ls /dev/disk/nvme 2>&1 | tr '\n' ' ')"
if [ ! -e "$D" ]; then
	say "nvme FAIL no $D"
	touch /tmp/nvme.done
	exit 0
fi

burn() {
	end=$(($(date +%s) + $1))
	while [ "$(date +%s)" -lt "$end" ]; do :; done
}
for i in 1 2 3; do burn 60 & done

start=$(date +%s)
round=0
while [ "$round" -lt 4 ]; do
	# 4 readers at once: several queues, waiters on the same queue
	for part in 0 1 2 3; do
		dd if="$D" of=/dev/null bs=128k count=512 skip=$((part * 512)) \
			> /tmp/nvme-r$part.txt 2>&1 &
	done
	wait
	for part in 0 1 2 3; do
		say "nvme read round $round part $part: $(tail -1 /tmp/nvme-r$part.txt)"
	done
	dd if=/dev/urandom of=/tmp/nvme-pattern bs=64k count=64 2> /dev/null
	dd if=/tmp/nvme-pattern of="$D" bs=64k count=64 seek=$((round * 64)) \
		conv=notrunc > /tmp/nvme-w.txt 2>&1
	dd if="$D" of=/tmp/nvme-back bs=64k count=64 skip=$((round * 64)) \
		> /dev/null 2>&1
	if cmp -s /tmp/nvme-pattern /tmp/nvme-back; then
		say "nvme write round $round ok: $(tail -1 /tmp/nvme-w.txt)"
	else
		say "nvme FAIL write round $round read back differs"
	fi
	round=$((round + 1))
done
say "nvme load done in $(($(date +%s) - start)) s"
touch /tmp/nvme.done
