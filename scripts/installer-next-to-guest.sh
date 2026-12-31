#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# "Install next to Windows" checks in QEMU (docs/design/INSTALLER.md,
# section 6 step 4). Runs installer-check on every disk and compares with
# the disks of scripts/make-next-to-disks.sh, attached beside the R5 image.
# Writes /boot/home/users/user/trtest-out/next-to.txt and a PASS/FAIL line per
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
#   next-to-resize    also run ntfsresize's minimum and dry run
#                     (--no-action) on the room chosen on windows.img, once
#                     the ntfsresize package is in the image; never the
#                     real resize
# Use a fresh copy of the image for each boot (the planted files stay).

out=/boot/home/users/user/trtest-out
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
# Nothing is written unless both test disks are exactly what
# make-next-to-disks.sh made: one disk of each size, a GPT with the
# expected number of partitions, and each target partition of type
# "Microsoft basic data" with the expected name.
if [ -e /boot/home/users/user/next-to-prepare ]; then
	"$check" --no-mount > "$out/prepare-disks.txt" 2>&1
	stop() {
		note "FAIL prepare: $*; nothing written"
		note "done, 1 failed"
		sync
		say "done 1"
		exit 1
	}
	# The raw device's folder of the one disk with that size; a partition
	# is <raw folder>/<index from 0>.
	disk_dir() {
		awk -v want="$1" "$disk_size_awk"' is_size($0) { print $2 }' \
			"$out/prepare-disks.txt" > "$out/prepare-match.txt"
		if [ "$(wc -l < "$out/prepare-match.txt")" -ne 1 ]; then
			return 1
		fi
		sed 's,/raw$,,' "$out/prepare-match.txt"
	}
	# The GPT of <raw device>, read directly (512-byte sectors, as QEMU's
	# virtio disks have): the signature, then the partition entries.
	gpt_header() {
		[ "$(dd if="$1" bs=1 skip=512 count=8 2> /dev/null)" = "EFI PART" ]
	}
	gpt_u() {
		# gpt_u <raw> <byte offset> <4|8>: a little-endian number
		od -An -tu"$3" -j "$2" -N "$3" "$1" | tr -d ' '
	}
	gpt_entry() {
		# gpt_entry <raw> <index from 1>: byte offset of that entry
		echo $(($(gpt_u "$1" 584 8) * 512 + ($2 - 1) * $(gpt_u "$1" 596 4)))
	}
	gpt_type() {
		od -An -tx1 -j "$(gpt_entry "$1" "$2")" -N 16 "$1" | tr -d ' \n'
	}
	gpt_name() {
		# The UTF-16LE name; the test names are ASCII.
		dd if="$1" bs=1 skip=$(($(gpt_entry "$1" "$2") + 56)) count=72 \
			2> /dev/null | tr -d '\000'
	}
	gpt_count() {
		n=0
		i=1
		total=$(gpt_u "$1" 592 4)
		while [ "$i" -le "$total" ]; do
			[ "$(gpt_type "$1" "$i")" != 00000000000000000000000000000000 ] \
				&& n=$((n + 1))
			i=$((i + 1))
		done
		echo "$n"
	}
	kBasicData=a2a0d0ebe5b9334487c068b6b72699c7
		# EBD0A0A2-B9E5-4433-87C0-68B6B72699C7 as stored on disk
	expect_disk() {
		# expect_disk <dir> <label> <partition count> [<index> <name>]...
		dir=$1 label=$2 count=$3
		shift 3
		raw=$dir/raw
		gpt_header "$raw" || stop "$label: no GPT on $raw"
		found=$(gpt_count "$raw")
		[ "$found" = "$count" ] \
			|| stop "$label: $found partitions on $raw, expected $count"
		while [ $# -ge 2 ]; do
			type=$(gpt_type "$raw" "$1")
			name=$(gpt_name "$raw" "$1")
			[ "$type" = "$kBasicData" ] \
				|| stop "$label: partition $1 has type $type, not basic data"
			[ "$name" = "$2" ] \
				|| stop "$label: partition $1 is named \"$name\", not \"$2\""
			[ -e "$dir/$(($1 - 1))" ] \
				|| stop "$label: $dir/$(($1 - 1)) missing"
			note "prepare: $label partition $1 \"$name\" checked"
			shift 2
		done
	}
	ntfs() {
		# ntfs <device> <name> <windows folder yes|no> <hiberfil header>
		if ! mkfs -q -t ntfs "$1" "$2" >> "$out/prepare.txt" 2>&1; then
			note "FAIL prepare: mkfs ntfs $1 $2"
			fails=$((fails + 1))
			return
		fi
		note "prepare: mkfs ntfs $1 $2 ok"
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
	windows=$(disk_dir 100) \
		|| stop "not exactly one 100 GB disk (see prepare-disks.txt)"
	asleep=$(disk_dir 60) \
		|| stop "not exactly one 60 GB disk (see prepare-disks.txt)"
	note "prepare: windows.img $windows, asleep.img $asleep"
	# All checks first, on both disks; only then any mkfs.
	expect_disk "$windows" windows.img 5 3 Windows
	expect_disk "$asleep" asleep.img 3 2 Windows 3 Data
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

# A held partition cannot be mounted (R5_DEVFS_HOLD_PARTITION). Tracker may
# have mounted the volume at start; then it is unmounted first.
raw=$(awk '/^disk / { print $2; exit }' "$out/windows.txt")
part=${raw%/raw}/2
[ -d /Windows ] && unmount /Windows > "$out/hold.txt" 2>&1
"$check" --hold "$part" >> "$out/hold.txt" 2>&1
expect "hold: a held partition stays unmounted" "hold: all passed" "$out/hold.txt"

if [ -e /boot/home/users/user/next-to-resize ]; then
	note "ntfsresize: $(/boot/system/bin/ntfsresize --version 2>&1 | head -1)"
	"$check" --resize-dry-run > "$out/next-to-resize.txt" 2>&1
	note "dry run exit $?"
	expect "resize: minimum read" "minimum: .*(No error)" "$out/next-to-resize.txt"
	expect "resize: dry run passed" "dry run: ok" "$out/next-to-resize.txt"
	expect "resize: ntfsresize said so" "read-only test run ended successfully" "$out/next-to-resize.txt"
	if [ "$(grep -c 'dry run to' "$out/next-to-resize.txt")" != 1 ]; then
		note "FAIL resize: dry run ran on more than one disk"
		fails=$((fails + 1))
	fi
fi

note "done, $fails failed"
sync
say "done $fails"
