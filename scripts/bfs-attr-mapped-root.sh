#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check of #6577: BFS reads a page of a file that it has locked itself.
# In WSL, after the image build:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_ROOT=scripts/bfs-attr-mapped-root.sh \
#   TRTEST_EXTRA=BIN/bfs_attr_mapped_test \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# It runs as root before Sign in, takes about a minute, and needs 256 MB on
# the boot volume and two processors. Good: "trtest: 6577 PASS", "trtest: 6577
# exit 0" and, as the last line, "trtest: done". A kernel from before the fix
# should stop with "rw_lock_read_unlock(): lock ... not read-locked".

PATH=/boot/system/bin:/bin:$PATH
export PATH
name=bfs_attr_mapped_test
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }

if cp /boot/home/users/user/$name /tmp/$name && chmod +x /tmp/$name; then
	say "6577 INFO $name starts"
	{ /tmp/$name /boot/home/attr6577 40 2>&1; echo "exit $?"; } \
		| while read -r line; do
			say "6577 $line"
		done
else
	say "6577 FAIL no program $name"
fi
sync
say "done"
