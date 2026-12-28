#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of the Haiku merge of December 2026 (#6329): threads that were
# never resumed, event queues and timers. Run in WSL, after the image build:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_GUEST=scripts/haiku-merge-guest.sh \
#   TRTEST_EXTRA=BIN/haiku_merge_test \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# Every line of the test (PASS and FAIL) goes to the trtest log; the same lines
# are in OUT/notes.txt. They come from distro/tests/kernel/haiku_merge_test.cpp.
# A kernel panic is a failure as well. It takes about 10 seconds.
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
say start
T=/boot/home/users/user/haiku_merge_test
chmod +x "$T"
"$T" > "$out/notes.txt" 2>&1
failures=$?
while IFS= read -r line; do say "$line"; done < "$out/notes.txt"
if [ $failures -eq 0 ] && grep -q "^0 failure" "$out/notes.txt"; then
	say "6329 PASS"
else
	say "6329 FAIL $failures"
fi
sync; sleep 5
say done
