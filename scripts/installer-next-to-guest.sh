#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# "Install next to Windows" checks in QEMU (docs/design/INSTALLER.md,
# section 6 step 4). Runs installer-check on every disk and compares with
# the disks of scripts/make-next-to-disks.sh, attached beside the R5 image.
# Writes /boot/home/trtest-out/next-to.txt and a PASS/FAIL line per
# expectation in notes.txt. Same harness as the other guest scripts:
#   TRTEST_GUEST=scripts/installer-next-to-guest.sh \
#   scripts/qemu-tracker-cleanup.py IMAGE OUT
# with the three test disks added to the QEMU line.

out=/boot/home/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
fails=0
expect() {
	# expect <label> <pattern> [<file>]
	if grep -q -- "$2" "${3:-$out/next-to.txt}"; then
		note "PASS $1"
	else
		note "FAIL $1 (no \"$2\")"
		fails=$((fails + 1))
	fi
}

say start
note "start $(date), id: $(id)"
sleep 20

# Each disk's block, from "disk " to the next "disk ".
installer-check --no-mount > "$out/next-to-nomount.txt" 2>&1
installer-check > "$out/next-to.txt" 2>&1
note "installer-check exit $?"
block() {
	awk -v want="$1" '
		/^disk / { keep = 0 }
		/^disk / && index($0, want) { keep = 1 }
		keep' "$out/next-to.txt"
}

# The test disks, told apart by size (100, 60 and 40 GiB).
block "100.0 GiB" > "$out/windows.txt"
block "60.0 GiB" > "$out/asleep.txt"
block "40.0 GiB" > "$out/bitlocker.txt"

expect "windows: Windows found" "system: Windows (EFI folder \"Microsoft\"" "$out/windows.txt"
expect "windows: Ubuntu found" "system: Ubuntu (EFI folder \"ubuntu\"" "$out/windows.txt"
expect "windows: HP folder is no system" "names: Windows and Ubuntu" "$out/windows.txt"
expect "windows: ext4 named" "\"ext4\"" "$out/windows.txt"
expect "windows: Windows folder seen" "windows-folder" "$out/windows.txt"
expect "windows: room chosen" "room (chosen): Windows" "$out/windows.txt"
expect "windows: suggested 64 GB" "suggested 64.0 GB\|suggested 59.6 GiB" "$out/windows.txt"
expect "windows: verdict possible" "verdict: possible" "$out/windows.txt"
expect "asleep: hibernated" "hibernated" "$out/asleep.txt"
expect "asleep: hiberfil header" "hiberfil \"HIBR\"" "$out/asleep.txt"
expect "asleep: Fast Startup journal" "cached-metadata" "$out/asleep.txt"
expect "asleep: verdict not shut down" "verdict: not shut down" "$out/asleep.txt"
expect "bitlocker: signature" "bitlocker" "$out/bitlocker.txt"
expect "bitlocker: Windows named" "system: Windows" "$out/bitlocker.txt"
expect "bitlocker: verdict encrypted" "verdict: encrypted" "$out/bitlocker.txt"
expect "no mount: journal still read" "cached-metadata" "$out/next-to-nomount.txt"
expect "no mount: NTFS not inspected" "not-inspected" "$out/next-to-nomount.txt"
expect "no mount: verdict refuses" "verdict: not shut down\|verdict: not inspected" "$out/next-to-nomount.txt"

# Nothing stays mounted that the check mounted.
df > "$out/df-after.txt" 2>&1
if grep -q "Windows\|Data\|EFI" "$out/df-after.txt"; then
	note "WARN a test volume is mounted after the check (Tracker may have mounted it at start)"
fi

note "done, $fails failed"
say "done $fails"
