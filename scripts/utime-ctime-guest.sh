#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #3375 (setting a file's times marks its status change
# time). Run in WSL, after the image build:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_GUEST=scripts/utime-ctime-guest.sh \
#   TRTEST_EXTRA=BIN/utime_ctime_test \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# OUT/notes.txt has one PASS or FAIL line per check of
# distro/tests/kernel/utime_ctime_test.cpp, on /tmp and on the home folder.
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
say start
T=/boot/home/users/user/utime_ctime_test
chmod +x "$T"
failures=0
for folder in /tmp /boot/home/users/user; do
	echo "== $folder" >> "$out/notes.txt"
	"$T" "$folder" >> "$out/notes.txt" 2>&1
	failures=$((failures + $?))
done
grep FAIL "$out/notes.txt" | while IFS= read -r line; do say "$line"; done
if [ $failures -eq 0 ] && ! grep -q FAIL "$out/notes.txt"; then
	say "5398 PASS"
else
	say "5398 FAIL $failures"
fi
sync; sleep 5
say done
