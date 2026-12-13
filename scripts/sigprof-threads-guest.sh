#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #3706 (profiling timers signal the busy threads). Run
# in WSL, after the image build:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_GUEST=scripts/sigprof-threads-guest.sh \
#   TRTEST_EXTRA=BIN/sigprof_threads_test \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# OUT/notes.txt has one PASS or FAIL line per check of
# distro/tests/kernel/sigprof_threads_test.cpp. No image change is needed:
# the fix is already in the kernel. The test spins four threads for a few
# seconds.
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
say start
T=/boot/home/users/user/sigprof_threads_test
chmod +x "$T"
"$T" > "$out/notes.txt" 2>&1
failures=$?
grep FAIL "$out/notes.txt" | while IFS= read -r line; do say "$line"; done
if [ $failures -eq 0 ] && grep -q "0 failure" "$out/notes.txt"; then
	say "PRNUM PASS"
else
	say "PRNUM FAIL $failures"
fi
sync; sleep 5
say done
