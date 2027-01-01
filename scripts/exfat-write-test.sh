#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
#
# Build the host exFAT writer and check images with mkfs.exfat and
# fsck.exfat. Those programs are only run; their source is not used.
# The host tool links exfat_update.cpp (exfat_map and exfat_write_bytes).
# The kernel reads and writes through DataStream::FindBlock and whole
# sectors on the device. That path is scripts/exfat-qemu-test.py.
# FindBlock's byte offset is the same formula as exfat_map.
set -eu
HERE="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$HERE/distro/kernel/src/add-ons/kernel/file_systems/exfat"
CXX="${CXX:-g++}"

# The directory and file data code of the driver, on a disk in memory. It
# needs no exfatprogs. The sources are copied next to the stand-ins so that
# their #include lines find those.
STUBS="$HERE/scripts/exfat-host"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
cp -r "$STUBS/." "$WORK/"
cp "$SRC/DirectoryIterator.cpp" "$SRC/DirectoryIterator.h" \
	"$SRC/CachedBlock.h" "$SRC/CachedClusters.h" "$SRC/exfat.h" "$SRC/exfat_transfer.cpp" "$WORK/"
"$CXX" -std=c++17 -Wall -Werror -DEXFAT_HOST_TEST -I"$SRC" \
	-c -o "$WORK/update.o" "$SRC/exfat_update.cpp"
"$CXX" -std=c++17 -Wall -Werror -I"$WORK" -o "$WORK/driver_test" \
	"$WORK/driver_test.cpp" "$WORK/DirectoryIterator.cpp" \
	"$WORK/exfat_transfer.cpp" "$WORK/update.o"
"$WORK/driver_test"
"$CXX" -std=c++17 -Wall -Werror -DEXFAT_HOST_TEST -I"$SRC" \
	-o "$WORK/bounds_test" "$STUBS/bounds_test.cpp" "$SRC/exfat_update.cpp"
"$WORK/bounds_test"

# A kernel stack is 16 KiB at most: no large buffers in the write code.
"$CXX" -std=c++17 -O2 -DEXFAT_HOST_TEST -I"$SRC" -Werror=frame-larger-than=3072 \
	-c -o "$WORK/exfat_update.o" "$SRC/exfat_update.cpp"

"$CXX" -std=c++17 -Wall -Wextra -Werror -DEXFAT_HOST_TEST -I"$SRC" \
	-o /tmp/exfat_host "$SRC/exfat_update.cpp" "$SRC/exfat_host.cpp"

if command -v mkfs.exfat >/dev/null 2>&1; then
	MK="$(command -v mkfs.exfat)"
	CK="$(command -v fsck.exfat)"
elif [[ -x /tmp/exfatprogs/usr/sbin/mkfs.exfat ]]; then
	MK=/tmp/exfatprogs/usr/sbin/mkfs.exfat
	CK=/tmp/exfatprogs/usr/sbin/fsck.exfat
else
	echo "mkfs.exfat is not installed (exfatprogs)" >&2
	exit 1
fi

run() {
	name=$1
	size=$2
	shift 2
	echo "== $name"
	truncate -s "$size" "/tmp/${name}.img"
	"$MK" -q "$@" "/tmp/${name}.img"
	/tmp/exfat_host "/tmp/${name}.img"
	"$CK" -n "/tmp/${name}.img"
}

run exfat-c4k 64M -c 4K
run exfat-c32k 32M -c 32K
run exfat-c128k 128M -c 128K
run exfat-s4k 64M -s 4K -c 4K

echo "== driver"
# The whole driver, below a small VFS with a file cache, on a disk in memory
# that can fail (scripts/exfat-host/vfs).
mkdir "$WORK/driver" "$WORK/images"
cp "$SRC"/*.cpp "$SRC"/*.h "$WORK/driver/"
rm "$WORK/driver/exfat_host.cpp"
cp -r "$STUBS/vfs/." "$WORK/driver/"
"$CXX" -std=c++17 -g -O1 -fsanitize=address,undefined -D_KERNEL_MODE \
	-I"$WORK/driver" -I"$HERE/distro/kernel/headers/private/kernel" \
	-o "$WORK/vfs_test" "$WORK"/driver/*.cpp
truncate -s 32M "$WORK/empty.img"
"$MK" -q -c 4K "$WORK/empty.img"
"$WORK/vfs_test" "$WORK/empty.img" "$WORK/images"
# These two tests leave a folder "d" that they damaged on purpose. fsck.exfat
# has to find that, and nothing else.
for name in clear-error wrong-count; do
	image="$WORK/images/$name.img"
	if "$CK" -n "$image" > "$WORK/damaged.txt" 2>&1; then
		echo "$name: the damage is gone" >&2
		exit 1
	fi
	if ! grep -q '^ERROR: /d: ' "$WORK/damaged.txt" \
		|| grep '^ERROR' "$WORK/damaged.txt" | grep -v '^ERROR: /d: '; then
		cat "$WORK/damaged.txt" >&2
		exit 1
	fi
	echo "$name: only the damage of the test itself"
	rm "$image"
done
for image in "$WORK"/images/*.img; do
	"$CK" -n "$image"
done

echo "== power cut"
truncate -s 32M /tmp/exfat-cut.img
"$MK" -q -c 8K /tmp/exfat-cut.img
/tmp/exfat_host /tmp/exfat-cut.img cut
"$CK" -n /tmp/exfat-cut.img

echo "== power cut during a move"
truncate -s 32M /tmp/exfat-move.img
"$MK" -q -c 4K /tmp/exfat-move.img
/tmp/exfat_host /tmp/exfat-move.img move

if [[ "${EXFAT_LARGE:-0}" == "1" ]]; then
	echo "== past 4 GiB"
	truncate -s 5G /tmp/exfat-large.img
	"$MK" -q -c 1M /tmp/exfat-large.img
	/tmp/exfat_host /tmp/exfat-large.img large
	"$CK" -n /tmp/exfat-large.img
fi

echo "exfat-write-test: clean"
