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
# A kernel panic is a failure as well. After about 20 seconds the same program
# cuts pieces out of memory that is being swapped (#6343, #6347). That fills the
# memory of the guest, so it needs 256 MB of free swap space, and takes a few
# minutes: give it 1 or 2 GB. It says SKIP without enough swap space.
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
say start
T=/boot/home/users/user/haiku_merge_test
chmod +x "$T"
"$T" > "$out/notes.txt" 2>&1
failures=$?
while IFS= read -r line; do say "$line"; done < "$out/notes.txt"
# the desktop is there and has its memory
sleep 20
say "swap starts"
: > "$out/swap.txt"
"$T" swap 2>&1 | while IFS= read -r line; do
	say "$line"
	echo "$line" >> "$out/swap.txt"
done
grep -q "^FAIL" "$out/swap.txt" && failures=$((failures + 1))
if [ $failures -eq 0 ] && grep -q "^0 failure" "$out/notes.txt" \
	&& grep -q "^0 failure" "$out/swap.txt"; then
	say "6329 PASS"
else
	say "6329 FAIL $failures"
fi
sync; sleep 5
say done
