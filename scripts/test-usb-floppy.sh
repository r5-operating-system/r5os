#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of how usb_disk gets the status of a USB floppy drive (issue
# #6449), with a made-up drive: scripts/usb-host/floppy/floppy_test.cpp.
#
#   scripts/test-usb-floppy.sh                   this tree: must pass
#   scripts/test-usb-floppy.sh <usb_disk.cpp>    another version of the driver
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
driver=src/add-ons/kernel/drivers/disk/usb/usb_disk/usb_disk.cpp
source=${1:-$root/distro/kernel/$driver}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

# usb_disk_clear_halt(), and from the data transfer up to the bulk-only part
awk '
	{ lines[NR] = $0 }
	/^usb_disk_clear_halt\(usb_pipe pipe\)$/ { first = NR - 1 }
	first && !firstEnd && /^}$/ { firstEnd = NR }
	/^struct transfer_data \{$/ { second = NR }
	/^usb_disk_operation_bulk\(/ && !secondEnd { secondEnd = NR - 2 }
	END {
		if (!first || !firstEnd || !second || !secondEnd)
			exit 1
		for (i = first; i <= firstEnd; i++)
			print lines[i]
		for (i = second; i <= secondEnd; i++) {
			# the bulk-only status, which floppy drives do not use
			if (lines[i + 1] ~ /^receive_csw_bulk\(/)
				skip = 1
			if (!skip)
				print lines[i]
			else if (lines[i] ~ /^}$/)
				skip = 0
		}
	}' "$source" > "$out/tested.h" || {
	echo "test-usb-floppy: cannot find the functions in $source" >&2
	exit 1
}
"${CXX:-g++}" -std=c++17 -g -Wall -Wno-unused -Wno-class-memaccess \
	-fsanitize=address,undefined -I"$out" \
	"$root/scripts/usb-host/floppy/floppy_test.cpp" -o "$out/test"
timeout 60 "$out/test"
