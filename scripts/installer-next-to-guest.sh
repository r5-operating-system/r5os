#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# "Install next to Windows" checks in QEMU (docs/design/INSTALLER.md,
# section 6 step 4). Runs installer-check on every disk and compares with
# the disks of scripts/make-next-to-disks.sh, attached beside the R5 image.
# Writes /boot/home/trtest-out/next-to.txt and a PASS/FAIL line per
# expectation in notes.txt. Only root may mount in R5, and the check
# mounts NTFS and EFI partitions read-only, so it runs as the root script
# of the harness (before Sign in); the copy started in the session exits:
#   TRTEST_ROOT=scripts/installer-next-to-guest.sh \
#   TRTEST_GUEST=scripts/installer-next-to-guest.sh \
#   scripts/qemu-tracker-cleanup.py IMAGE OUT
# with TRTEST_DISKS=<out>/windows.img:<out>/asleep.img:<out>/bitlocker.img.
# The harness passes no environment to the guest; a mode is an empty
# file planted in /boot/home with TRTEST_EXTRA:
#   next-to-prepare   step 2 of scripts/make-next-to-disks.sh: format and
#                     fill the NTFS partitions, no checks
# Use a fresh copy of the image for each boot (the planted files stay).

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

if [ "$(id -u)" != 0 ]; then
	# The session copy: the root copy does the work and says done.
	exit 0
fi
say start
note "start $(date), id: $(id)"
sleep 20

# installer-check is in non-packaged/bin, which the root launch job's PATH
# does not have: always call it by its full path.
bin=$(finddir B_SYSTEM_NONPACKAGED_BIN_DIRECTORY 2> /dev/null)
[ -n "$bin" ] || bin=/boot/system/non-packaged/bin
check=$bin/installer-check
if [ ! -x "$check" ]; then
	note "FAIL installer-check not found at $check"
	note "done, 1 failed"
	sync
	say "done 1"
	exit 1
fi
note "installer-check: $check"

# installer-check prints a disk as "disk <raw path> (<size>)" with
# string_for_size(): base 1024, labels KB/MB/GB, up to two decimals in the
# locale's format, so a 100 GiB test disk is "(100 GB)" or "(100.00 GB)".
# In awk, is_size(line) is true for the "disk" line of a disk of <want>
# GB.
disk_size_awk='function is_size(line) {
	return line ~ ("^disk .*\\(" want "([.,]0+)? GB\\)")
}
'

# Step 2 of scripts/make-next-to-disks.sh: R5 formats the NTFS partitions
# (WSL has no mkntfs) and fills them, then unmounts them. No checks.
if [ -e /boot/home/next-to-prepare ]; then
	"$check" --no-mount > "$out/prepare-disks.txt" 2>&1
	# The raw device of the disk with that size; a partition is
	# <raw folder>/<index from 0>.
	disk_dir() {
		awk -v want="$1" "$disk_size_awk"' is_size($0) { print $2 }' \
			"$out/prepare-disks.txt" | head -1 | sed 's,/raw$,,'
	}
	ntfs() {
		# ntfs <device> <name> <windows folder yes|no> <hiberfil header>
		if [ ! -e "$1" ]; then
			note "FAIL prepare: $1 missing"
			fails=$((fails + 1))
			return
		fi
		mkfs -q -t ntfs "$1" "$2" >> "$out/prepare.txt" 2>&1
		note "prepare: mkfs ntfs $1 $2 exit $?"
		sleep 3
		# The mount_server may have mounted the new volume; take it back.
		[ -d "/$2" ] && unmount "/$2" >> "$out/prepare.txt" 2>&1
		mkdir -p /tmp/next-to-ntfs
		if ! mount -t ntfs "$1" /tmp/next-to-ntfs >> "$out/prepare.txt" 2>&1; then
			note "FAIL prepare: mount $1"
			fails=$((fails + 1))
			return
		fi
		[ "$3" = yes ] && mkdir -p /tmp/next-to-ntfs/Windows/System32
		[ -n "$4" ] && printf '%s' "$4" > /tmp/next-to-ntfs/hiberfil.sys
		ls -la /tmp/next-to-ntfs >> "$out/prepare.txt" 2>&1
		sync
		unmount /tmp/next-to-ntfs >> "$out/prepare.txt" 2>&1
		note "prepare: $2 on $1 filled, unmount exit $?"
	}
	windows=$(disk_dir 100)
	asleep=$(disk_dir 60)
	note "prepare: windows.img $windows, asleep.img $asleep"
	if [ -z "$windows" ] || [ -z "$asleep" ]; then
		note "FAIL prepare: test disks not found (see prepare-disks.txt)"
		note "done, 1 failed"
		sync
		say "done 1"
		exit 1
	fi
	ntfs "$windows/2" Windows yes ""
	ntfs "$asleep/1" Windows yes "HIBR"
	ntfs "$asleep/2" Data no ""
	sync
	note "done, $fails failed"
	sync
	say "done $fails"
	exit 0
fi

# Each disk's block, from "disk " to the next "disk ".
"$check" --no-mount > "$out/next-to-nomount.txt" 2>&1
"$check" > "$out/next-to.txt" 2>&1
note "installer-check exit $?"
block() {
	awk -v want="$1" "$disk_size_awk"'
		/^disk / { keep = 0 }
		is_size($0) { keep = 1 }
		keep' "$out/next-to.txt"
}

# The test disks, told apart by size (100, 60 and 40 GiB).
block 100 > "$out/windows.txt"
block 60 > "$out/asleep.txt"
block 40 > "$out/bitlocker.txt"

expect "windows: Windows found" "system: Windows (EFI folder \"Microsoft\"" "$out/windows.txt"
expect "windows: Ubuntu found" "system: Ubuntu (EFI folder \"ubuntu\"" "$out/windows.txt"
expect "windows: HP folder is no system" "names: Windows and Ubuntu" "$out/windows.txt"
expect "windows: ext4 named" "\"ext4\"" "$out/windows.txt"
expect "windows: Windows folder seen" "windows-folder" "$out/windows.txt"
expect "windows: room chosen" "room (chosen): Windows" "$out/windows.txt"
# 64 GB is suggested when it fits; on this disk R5 can have at most
# 70 GiB - used - 20 GB (about 55 GB), so the suggestion is that maximum.
expect "windows: suggested is R5's maximum" "to \([0-9.,]* GB\), suggested \1" "$out/windows.txt"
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
sync
say "done $fails"
