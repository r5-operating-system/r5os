#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #3293 (pread and pwrite on a socket fail with ESPIPE).
# Run in WSL, after the image build:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_GUEST=scripts/pread-espipe-guest.sh \
#   TRTEST_EXTRA=BIN/pread_espipe_test \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# OUT/notes.txt has one PASS or FAIL line per check of
# distro/tests/kernel/pread_espipe_test.cpp.
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
say start
T=/boot/home/users/user/pread_espipe_test
chmod +x "$T"
"$T" /tmp > "$out/notes.txt" 2>&1
failures=$?
grep FAIL "$out/notes.txt" | while IFS= read -r line; do say "$line"; done
if [ $failures -eq 0 ] && ! grep -q FAIL "$out/notes.txt"; then
	say "PRNUM PASS"
else
	say "PRNUM FAIL $failures"
fi
sync; sleep 5
say done
