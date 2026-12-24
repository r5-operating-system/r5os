#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #5620 (setlocale() from several threads). Give the guest
# at least two processors. Run in WSL, after the image build:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_GUEST=scripts/setlocale-race-guest.sh \
#   TRTEST_EXTRA=BIN/setlocale_stress \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# On an image from before the fix the program ends in the debugger or by a
# signal, most of the time in the first seconds.
PATH=/boot/system/bin:/bin:$PATH
export PATH
home=/boot/home/users/user
out=$home/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
say start
chmod +x "$home/setlocale_stress"
"$home/setlocale_stress" 20 > "$out/notes.txt" 2>&1
code=$?
grep -E "KiB more|ns with" "$out/notes.txt" | while read -r line; do
	say "5620 INFO $line"
done
if [ $code -eq 0 ] && grep -q '^PASS' "$out/notes.txt"; then
	say "5620 $(grep '^PASS' "$out/notes.txt")"
else
	say "5620 FAIL exit $code: $(tail -1 "$out/notes.txt")"
fi
sync; sleep 5
say done
