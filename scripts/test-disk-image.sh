#!/bin/bash
# Copyright 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Runs the kernel's KFileDiskDevice.cpp on a PC, with files in a temporary
# folder. A disk image must stay when its path cannot be looked up for a
# moment, and go when its file is deleted.
#
# usage: scripts/test-disk-image.sh [folder with another KFileDiskDevice.cpp]

set -eu

root="$(cd "$(dirname "$0")/.." && pwd)"
source="${1:-$root/distro/kernel/src/system/kernel/disk_device_manager}"
headers="$root/distro/kernel/headers/private/kernel/disk_device_manager"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

mkdir "$work/include" "$work/files"
cp "$root/scripts/disk-image-host/KDiskDevice.h" "$work/include/"
cp "$headers/KFileDiskDevice.h" "$work/include/"
echo '#include "KDiskDevice.h"' > "$work/include/host.h"
for header in OS devfs Drivers KernelExport KDiskDeviceUtils KPath \
	fs_interface; do
	ln -s host.h "$work/include/$header.h"
done

# only the driver code gets the stat() that can fail
flags="-std=c++17 -g -Wall -fsanitize=address,undefined -I$work/include"
"${CXX:-g++}" $flags -D__HAIKU__ -Dstat\(p,s\)=host_stat\(p,s\) \
	-c "$source/KFileDiskDevice.cpp" -o "$work/device.o" &
"${CXX:-g++}" $flags -c "$root/scripts/disk-image-host/test.cpp" \
	-o "$work/test.o"
wait $!
"${CXX:-g++}" -fsanitize=address,undefined "$work/device.o" "$work/test.o" \
	-o "$work/test"
"$work/test" "$work/files"
