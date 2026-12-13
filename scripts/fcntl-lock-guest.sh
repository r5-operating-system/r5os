#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #3898 (fcntl lock downgrade). Run in WSL, after the
# image build:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_GUEST=scripts/fcntl-lock-guest.sh \
#   TRTEST_EXTRA=BIN/fcntl_lock_test \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# OUT/notes.txt has one PASS or FAIL line per check of
# distro/tests/kernel/fcntl_lock_test.cpp.
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
say start
chmod +x /boot/home/users/user/fcntl_lock_test
/boot/home/users/user/fcntl_lock_test > "$out/notes.txt" 2>&1
say "fcntl_lock_test exit $?"
grep FAIL "$out/notes.txt" | while IFS= read -r line; do say "$line"; done
sync; sleep 5
say done
