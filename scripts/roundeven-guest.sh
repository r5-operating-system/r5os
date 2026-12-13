#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #3382 (roundeven, roundevenf and roundevenl). Run in WSL,
# after the image build:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_GUEST=scripts/roundeven-guest.sh \
#   TRTEST_EXTRA=BIN/roundeven_test \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# OUT/notes.txt has one PASS or FAIL line per check of
# distro/tests/kernel/roundeven_test.cpp. The program starts only when
# libroot exports the three functions.
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
say start
T=/boot/home/users/user/roundeven_test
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
