#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #5916 (memory given back while a file is read into memory
# behind it). Give the guest at least two processors. Run in WSL, after the
# image build:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_GUEST=scripts/unmap-read-guest.sh \
#   TRTEST_EXTRA=BIN/unmap_read_stress \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# The first lines are the time of munmap() for many small holes, to compare
# kernels. They come before the reads, so an old kernel prints them too.
#
# On an image from before the fix the kernel panics after that;
# "get_memory_map() called on unmapped memory!" is then in OUT/serial.log and
# the guest never finishes.
PATH=/boot/system/bin:/bin:$PATH
export PATH
home=/boot/home/users/user
out=$home/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
say start
chmod +x "$home/unmap_read_stress"
"$home/unmap_read_stress" holes > "$out/holes.txt" 2>&1
holes=$?
while read -r line; do
	say "5916 $line"
done < "$out/holes.txt"
sync
"$home/unmap_read_stress" 60 "$home/unmap_read_stress.data" \
	> "$out/notes.txt" 2>&1
code=$?
grep -E '^(INFO|SKIP|FAIL|PASS device)' "$out/notes.txt" | head -20 \
	| while read -r line; do
	say "5916 $line"
done
if [ $holes -ne 0 ]; then
	say "5916 FAIL holes, exit $holes"
elif [ $code -eq 0 ] && grep -q '^PASS [0-9]' "$out/notes.txt"; then
	say "5916 $(grep '^PASS [0-9]' "$out/notes.txt")"
else
	say "5916 FAIL exit $code: $(tail -1 "$out/notes.txt")"
fi
sync; sleep 5
say done
