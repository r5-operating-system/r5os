#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# A small test disk that looks like a Windows disk to R5's checks
# (r5_is_windows_volume(), installer audit M4): GPT with an EFI system
# partition "EFI" holding EFI/Microsoft/Boot/bootmgfw.efi, a Microsoft
# reserved partition and a FAT data partition "WINDATA". Runs in WSL as a
# normal user with sgdisk and mtools; no sudo, no loop devices.
# scripts/admin-trust-guest.sh mounts it with DriveSetup (#5051).
#
# Usage: scripts/make-windows-fat-disk.sh OUT.img
set -eu
img="$1"
rm -f "$img"
truncate -s 256M "$img"
# Not -q: with it this sgdisk does not write the table.
sgdisk -o \
	-n 1:2048:+64M -t 1:EF00 -c 1:"EFI system partition" \
	-n 2:0:+16M -t 2:0C01 -c 2:"Microsoft reserved partition" \
	-n 3:0:+128M -t 3:0700 -c 3:"Basic data partition" "$img" > /dev/null
start() { sgdisk -i "$1" "$img" | awk '/First sector/ {print $3}'; }
part="$img.part"
trap 'rm -f "$part" "$part.efi"' EXIT
# Each FAT volume is made in a file of the partition's size and copied in.
truncate -s 64M "$part"
mformat -i "$part" -F -v EFI ::
mmd -i "$part" ::/EFI ::/EFI/Microsoft ::/EFI/Microsoft/Boot
echo "not a loader" > "$part.efi"
mcopy -i "$part" "$part.efi" ::/EFI/Microsoft/Boot/bootmgfw.efi
dd if="$part" of="$img" bs=512 seek="$(start 1)" conv=notrunc status=none
rm -f "$part"
truncate -s 128M "$part"
mformat -i "$part" -F -v WINDATA ::
dd if="$part" of="$img" bs=512 seek="$(start 3)" conv=notrunc status=none
echo "made $img"
