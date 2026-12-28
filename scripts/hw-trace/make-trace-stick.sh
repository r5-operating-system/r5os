#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Builds one stick image for a Linux reference capture
# (docs/HARDWARE-BRINGUP.md): a Linux live ISO with a FAT32 partition
# labelled R5TRACE after it, holding the capture files. The live system
# mounts it with "mount -L R5TRACE /mnt". Write the result with
# scripts/write-stick.py like every stick. Runs in WSL; needs mtools.
#
# Usage: make-trace-stick.sh <live.iso> <out.img> <file>...
#   A file is copied under its own name; NAME=path copies it as NAME.
#   A directory is copied with its files (NAME=dir names it).
#   Shell scripts and .py files get LF line endings.
#   FAT_MB is the size of the partition in MiB (default 512).
set -eu
[ $# -ge 3 ] || { echo "usage: $0 <live.iso> <out.img> <file>..."; exit 1; }
ISO=$1
IMG=$2
shift 2
FAT_MB=${FAT_MB:-512}

iso_bytes=$(stat -c %s "$ISO")
# The data partition starts on the next MiB after the ISO.
start=$(( (iso_bytes + 1048575) / 1048576 * 1048576 ))
sectors=$(( FAT_MB * 2048 ))
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# 1. The FAT32 file system, with the capture files. mcopy asks what to do with a
# name that FAT does not take; without an answer it stops.
truncate -s ${FAT_MB}M "$work/fat.img"
mformat -i "$work/fat.img" -F -v R5TRACE -T $sectors -h 64 -s 32 \
	-H $(( start / 512 )) ::
for f in "$@"; do
	case $f in
		*=*) name=${f%%=*}; src=${f#*=} ;;
		*) name=$(basename "$f"); src=$f ;;
	esac
	if [ -d "$src" ]; then
		# A directory is copied as it is, with its files.
		mcopy -s -i "$work/fat.img" "$src" "::$name" < /dev/null
		echo "added $name/ ($(ls "$src" | wc -l) files)"
		continue
	fi
	case $name in
		*.sh|*.py) tr -d '\r' < "$src" > "$work/$name" ;;
		*) cp "$src" "$work/$name" ;;
	esac
	mcopy -i "$work/fat.img" "$work/$name" "::$name" < /dev/null
	echo "added $name"
done

# 2. The ISO, then the partition at $start.
cp "$ISO" "$IMG"
truncate -s $(( start + FAT_MB * 1048576 )) "$IMG"
dd if="$work/fat.img" of="$IMG" bs=1M seek=$(( start / 1048576 )) \
	conv=notrunc status=none

# 3. An MBR entry (type 0Ch, FAT32 LBA) in the first free slot.
python3 - "$IMG" $(( start / 512 )) $sectors <<'PY'
import struct, sys
path, lba, count = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
with open(path, 'r+b') as f:
	mbr = bytearray(f.read(512))
	if mbr[510:512] != b'\x55\xaa':
		sys.exit('the ISO has no MBR; cannot add a partition')
	types = [mbr[446 + 16 * i + 4] for i in range(4)]
	if 0xee in types:
		sys.exit('the ISO has a GPT; this script only adds MBR partitions')
	# A slot is free only when all 16 bytes are 0: archiso's own ISO
	# partition has type 00h but a start and a size.
	free = [i for i in range(4) if not any(mbr[446 + 16 * i:462 + 16 * i])]
	if not free:
		sys.exit('no free MBR slot')
	o = 446 + 16 * free[0]
	mbr[o:o + 16] = bytes([0, 0xfe, 0xff, 0xff, 0x0c, 0xfe, 0xff, 0xff]) + \
		struct.pack('<II', lba, count)
	f.seek(0)
	f.write(mbr)
	print('partition %d: FAT32 R5TRACE at LBA %d, %d sectors' % (free[0] + 1,
		lba, count))
PY
echo "done: $IMG ($(stat -c %s "$IMG") bytes)"
