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
#   next-to-shrink    the real shrink, on a disk that is a file, and nothing
#                     else. Attach one empty disk of 8 GiB instead of the three:
#                     truncate -s 8G shrink.img; TRTEST_DISKS=shrink.img. The
#                     guest formats it and restarts itself twice.
#   next-to-package   adds a package with a file system while a partition is
#                     held, and nothing else. The same empty disk of 8 GiB.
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

# The real shrink (install_ntfs_shrink()), on a file that is registered as a
# disk. installer-check refuses every other disk.
if [ -e /boot/home/users/user/next-to-shrink ] \
	|| [ -e /boot/home/users/user/next-to-package ]; then
	home=/boot/home/users/user
	state=$home/next-to-shrink-state
	log=$out/shrink.txt
	finish() {
		note "done, $fails failed"
		sync
		say "done $fails"
		exit 0
	}
	stop() {
		note "FAIL shrink: $*"
		fails=$((fails + 1))
		finish
	}
	# The file system on the test disk, and the image in it as a disk.
	attach() {
		[ -d /next-to-shrink ] && unmount /next-to-shrink >> "$log" 2>&1
		mkdir -p /shrink-test
		mount -t bfs "$disk" /shrink-test >> "$log" 2>&1 \
			|| stop "cannot mount $disk"
	}
	register() {
		diskimage register /shrink-test/windows.img > "$out/register.txt" 2>&1
		raw=$(sed -n 's/^Registered file as disk device "\(.*\)" with.*/\1/p' \
			"$out/register.txt")
		part=${raw%/raw}/0
		[ -n "$raw" ] && [ -e "$part" ] || stop "no partition in the image"
	}
	automounted() {
		# The mount_server may have mounted the volume.
		sleep 3
		[ -d /Shrink ] && unmount /Shrink >> "$log" 2>&1
	}
	# A new volume with 200 MiB of data behind 600 MiB that is free again, so
	# that ntfsresize has something to move.
	fresh() {
		mkfs -q -t ntfs "$part" Shrink >> "$log" 2>&1 || stop "mkfs ntfs"
		automounted
		mkdir -p /tmp/next-to-ntfs
		mount -t ntfs "$part" /tmp/next-to-ntfs >> "$log" 2>&1 \
			|| stop "mount $part"
		dd if=/dev/zero of=/tmp/next-to-ntfs/gone bs=1M count=600 2>> "$log"
		dd if=/dev/urandom of=/tmp/next-to-ntfs/stays bs=1M count=200 \
			2>> "$log"
		sync
		sum=$(sha256sum < /tmp/next-to-ntfs/stays)
		rm /tmp/next-to-ntfs/gone
		unmount /tmp/next-to-ntfs >> "$log" 2>&1
	}
	# intact <label>: smaller now, sound for ntfsresize, and the data is there.
	# (--force: every resize leaves the volume marked for chkdsk.)
	intact() {
		ntfsresize --info --force "$part" > "$out/info.txt" 2>&1
		code=$?
		cat "$out/info.txt" >> "$log"
		size=$(sed -n 's/^Current volume size *: *\([0-9]*\) bytes.*/\1/p' \
			"$out/info.txt")
		if [ "$code" = 0 ] && [ "${size:-999999999999}" -le 419430400 ]; then
			note "PASS $1: ntfsresize finds a sound volume of $size bytes"
		else
			note "FAIL $1: ntfsresize exit $code, size \"$size\""
			fails=$((fails + 1))
		fi
		mount -ro -t ntfs "$part" /tmp/next-to-ntfs >> "$log" 2>&1
		if [ "$(sha256sum < /tmp/next-to-ntfs/stays)" = "$sum" ]; then
			note "PASS $1: the data is the same"
		else
			note "FAIL $1: the data has changed"
			fails=$((fails + 1))
		fi
		unmount /tmp/next-to-ntfs >> "$log" 2>&1
	}
	# restart <n> <options of shutdown>: a program says that it writes for 40
	# seconds; its file is only there after the start when the restart waited.
	restart() {
		echo "$1 $disk" > "$state"
		"$check" --write "$part" 40 "$home/next-to-shrink-proof$1" \
			>> "$log" 2>&1 &
		sleep 3
		sync
		shift
		shutdown "$@"
		sleep 300
		stop "shutdown $* did not restart"
	}
	restarted() {
		# restarted <n> <label> <line in the syslog>
		if [ "$(cat "$home/next-to-shrink-proof$1" 2> /dev/null)" = ended ]; then
			note "PASS $2 waited until the write had ended"
		else
			note "FAIL $2 did not wait for the write"
			fails=$((fails + 1))
		fi
		cat /boot/system/var/log/syslog.old /boot/system/var/log/syslog \
			> "$out/syslog-restart.txt" 2> /dev/null
		expect "$2 says so in the syslog" "$3" "$out/syslog-restart.txt"
	}

	if [ -e "$state" ]; then
		read -r step disk < "$state"
		if [ "$step" = 1 ]; then
			restarted 1 "shutdown -r" "the shutdown waits for a program"
			attach
			register
			restart 2 -q -r
		fi
		restarted 2 "shutdown -q -r" "shutdown: waits for a program"
		finish
	fi

	"$check" --no-mount > "$out/shrink-disks.txt" 2>&1
	awk -v want=8 "$disk_size_awk"' is_size($0) { print $2 }' \
		"$out/shrink-disks.txt" > "$out/shrink-match.txt"
	[ "$(wc -l < "$out/shrink-match.txt")" -eq 1 ] \
		|| stop "not exactly one 8 GB disk"
	disk=$(cat "$out/shrink-match.txt")
	[ "$(dd if="$disk" bs=1M count=1 2> /dev/null | tr -d '\000' | wc -c)" \
		-eq 0 ] || stop "$disk is not empty; nothing written"
	mkfs -q -t bfs "$disk" next-to-shrink >> "$log" 2>&1 || stop "mkfs bfs"
	sleep 3
	attach
	# An MBR with one NTFS partition of 1 GiB that starts at 1 MiB.
	img=/shrink-test/windows.img
	dd if=/dev/zero of=$img bs=1M count=1025 2>> "$log"
	printf '\000\376\377\377\007\376\377\377\000\010\000\000\000\000\040\000' \
		| dd of=$img bs=1 seek=446 conv=notrunc 2>> "$log"
	printf '\125\252' | dd of=$img bs=1 seek=510 conv=notrunc 2>> "$log"
	register
	note "shrink: $part in $img on $disk"

	# A package with a file system lets the kernel look at all disks again
	# (RescanDiskSystems()). The file system is R5's btrfs with another module
	# name of the same length, so it is a new one.
	if [ -e "$home/next-to-package" ]; then
		new=file_systems/btrf2
		src=/tmp/next-to-package
		mkdir -p "$src/add-ons/kernel/file_systems" /tmp/next-to-ntfs
		LC_ALL=C sed 's,file_systems/btrfs,file_systems/btrf2,g' \
			/boot/system/add-ons/kernel/file_systems/btrfs \
			> "$src/add-ons/kernel/$new"
		chmod 755 "$src/add-ons/kernel/$new"
		cat > "$src/.PackageInfo" << 'EOF'
name			r5_file_system_test
version			1-1
architecture	any
summary			"File system test"
description		"A file system for installer-next-to-guest.sh."
packager		"R5 Operating System Contributors"
vendor			"R5 Operating System"
licenses		{ "MIT" }
copyrights		{ "2026 R5 Operating System Contributors" }
provides		{ r5_file_system_test = 1-1 }
EOF
		package create -q -C "$src" /tmp/r5_file_system_test-1-1-any.hpkg \
			>> "$log" 2>&1 || stop "package create"
		mkfs -q -t ntfs "$part" Shrink >> "$log" 2>&1 || stop "mkfs ntfs"
		automounted
		"$check" --disk-systems > "$out/systems-before.txt" 2>&1
		grep -q "$new" "$out/systems-before.txt" \
			&& stop "$new is there already"

		"$check" --write "$part" 120 "$out/package-write.txt" >> "$log" 2>&1 &
		writer=$!
		sleep 2
		/bin/pkgman install -y /tmp/r5_file_system_test-1-1-any.hpkg \
			>> "$log" 2>&1
		note "package: pkgman exit $?"
		n=0
		while [ $n -lt 30 ]; do
			"$check" --disk-systems > "$out/systems-after.txt" 2>&1
			grep -q "$new" "$out/systems-after.txt" && break
			n=$((n + 1))
			sleep 1
		done
		expect "package: the kernel knows the file system" "$new" \
			"$out/systems-after.txt"
		# It is in the list before the kernel has looked at the disks.
		sleep 5
		mount -ro -t ntfs "$part" /tmp/next-to-ntfs > "$out/package-held.txt" 2>&1
		code=$?
		[ "$code" = 0 ] && unmount /tmp/next-to-ntfs >> "$log" 2>&1
		if [ -e "$out/package-write.txt" ]; then
			note "FAIL package: the hold had ended before the mount was tried"
			fails=$((fails + 1))
		elif [ "$code" != 0 ]; then
			note "PASS package: still held after the package was added"
		else
			note "FAIL package: mounted while it is held"
			fails=$((fails + 1))
		fi
		wait "$writer"
		"$check" --hold "$part" > "$out/hold.txt" 2>&1
		expect "package: mount, hold and table as before" "hold: all passed" \
			"$out/hold.txt"
		automounted
		if mkfs -q -t ntfs "$part" Shrink >> "$log" 2>&1; then
			note "PASS package: the partition can be formatted again"
		else
			note "FAIL package: the partition cannot be formatted"
			fails=$((fails + 1))
		fi
		finish
	fi

	"$check" --shrink "$disk" 400 > "$out/shrink-real.txt" 2>&1
	expect "shrink: a real disk is refused" "shrink: refused" \
		"$out/shrink-real.txt"

	fresh
	"$check" --shrink "$part" 400 > "$out/shrink-ok.txt" 2>&1
	expect "shrink: held while it writes" "shrink: all passed" \
		"$out/shrink-ok.txt"
	automounted
	intact "shrink"

	fresh
	"$check" --shrink "$part" 400 die > "$out/shrink-die.txt" 2>&1
	expect "killed: during the write" "^shrink: writing" "$out/shrink-die.txt"
	# ntfsresize goes on alone, and has the hold until it ends.
	n=0
	while ps | grep -v grep | grep -q "/ntfsresize " && [ $n -lt 300 ]; do
		n=$((n + 1))
		sleep 1
	done
	note "killed: ntfsresize ended $n s later"
	automounted
	intact "killed"

	fresh
	"$check" --shrink "$part" 400 fail > "$out/shrink-fail.txt" 2>&1
	expect "failed write: stays held" "shrink: all passed" \
		"$out/shrink-fail.txt"

	fresh
	"$check" --hold "$part" > "$out/hold.txt" 2>&1
	expect "hold: on a disk that is a file" "hold: all passed" "$out/hold.txt"
	automounted
	restart 1 -r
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
