#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #6573 (a writable clone of a mapping of a file that is open
# for reading only). Run in WSL, after the image build:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_GUEST=scripts/clone-rights-guest.sh \
#   TRTEST_EXTRA=BIN/clone_rights_test \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# A kernel from before the fix should give FAIL for three lines: "a writable
# clone is refused", "the file is not changed" and "a writable clone of that
# clone is refused". All others should PASS there too.
PATH=/boot/system/bin:/bin:$PATH
export PATH
home=/boot/home/users/user
out=$home/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
say start
chmod +x "$home/clone_rights_test"
"$home/clone_rights_test" "$home/clone_rights_test.data" \
	> "$out/notes.txt" 2>&1
code=$?
while read -r line; do
	say "6573 $line"
done < "$out/notes.txt"
[ $code -eq 0 ] || say "6573 FAIL exit $code"
sync
say done
