#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Tests the Wi-Fi stack of the Intel cards (openbsd_wlan) on the computer that
# builds R5, with made-up frames, AddressSanitizer and UBSan
# (docs/WIFI.md, docs/design/WIFI6-COMPARE.md). Run it in WSL.
# Usage: test-wifi-openbsd.sh [seconds] [runs]
#   seconds: how long each run sends random frames (default 50)
#   runs:    how many of those run at the same time (default 4)
# HAIKU is the Haiku tree. It is only read; everything is built in a new
# temporary folder. The stack itself comes from distro/ of this checkout.
set -eu
cd "$(dirname "$0")/.."
root="$PWD"
seconds="${1:-50}"
runs="${2:-4}"
HAIKU="${HAIKU:-$HOME/r5os/haiku}"
work="$(mktemp -d "${TMPDIR:-/tmp}/wifi-openbsd-XXXXXX")"
trap 'rm -r -- "${work:?}"' EXIT

mkdir -p "$work/src/libs" "$work/build" "$work/out"
cp -r "$HAIKU/headers" "$work/headers"
cp -r "$HAIKU/src/libs/compat" "$work/src/libs/compat"
cp -r "$HAIKU/build/config_headers" "$work/build/config_headers"
for part in graphics desktop bluetooth media network rest kernel; do
	for directory in headers src/libs/compat; do
		if [ -d "distro/$part/$directory" ]; then
			mkdir -p "$work/$directory"
			cp -r "distro/$part/$directory/." "$work/$directory/"
		fi
	done
done
# a Windows checkout can have CRLF
grep -rlZ $'\r' --include='*.[ch]' --include='*.cpp' "$work/src" "$work/headers" \
	| xargs -0 -r sed -i 's/\r$//'
cd "$work"

compat=src/libs/compat
stack=$compat/openbsd_wlan
system="-nostdinc -isystem $(gcc -print-file-name=include)"
for directory in os os/kernel os/support os/storage os/drivers os/net posix "" \
		config build bsd gnu private private/net private/shared \
		private/kernel/util private/network private/system \
		private/system/arch/x86_64 private/kernel private/kernel/arch/x86 \
		private/kernel/arch/x86_64 \
		private/kernel/boot/platform/bios_ia32; do
	system="$system -Iheaders/$directory"
done
system="$system -Ibuild/config_headers"
# The stack shifts bytes to the top of an int and reads words that are not
# aligned; gcc defines both on this CPU, so those two checks are off.
flags="-O1 -g -w -fno-builtin -fno-pie -fno-omit-frame-pointer
	-fsanitize=address,undefined -fno-sanitize=alignment,shift-base
	-fno-sanitize-recover=all -fno-stack-protector -U_FORTIFY_SOURCE
	-D__HAIKU__ -U__linux__ -Ulinux -U__gnu_linux__ -D_KERNEL_MODE
	-D__HAIKU_ARCH_x86_64 -DARCH_x86_64 -D_KERNEL=1 -DDEBUG=1
	-Wno-incompatible-pointer-types -Wno-int-conversion"
freebsd="-I$compat/freebsd_network -I$compat/freebsd_network/compat"
openbsd="-I$stack/net80211 -I$stack -I$compat/openbsd_network/compat $freebsd"

{
	for file in $(sed 's/#.*//' "$stack/net80211/Jamfile" \
			| grep -o '[a-z0-9_]*\.c\b' | sort -u); do
		echo "openbsd $(find "$stack" "$compat/openbsd_network" -name "$file" \
			| head -1)"
	done
	for file in mbuf fbsd_uipc_mbuf fbsd_if_media; do
		echo "freebsd $compat/freebsd_network/$file.c"
	done
	echo "openbsd $root/scripts/wifi-host/openbsd-stack-test.c"
	echo "freebsd $root/scripts/wifi-host/openbsd-stack-kernel.c"
} > files
export flags system freebsd openbsd
xargs -P 6 -L 1 bash -c 'gcc $flags ${!0} $system -c "$1" \
	-o "out/$(basename "$1").o"' < files
gcc -no-pie -fsanitize=address,undefined out/*.o -o test

export UBSAN_OPTIONS=print_stacktrace=1
mkdir -p "$root/generated/wifi"
jobs=()
for run in $(seq "$runs"); do
	./test all "$seconds" "$run" \
		> "$root/generated/wifi/openbsd-stack-$run.log" 2>&1 &
	jobs+=($!)
done
status=0
for job in "${jobs[@]}"; do
	wait "$job" || status=1
done
cat "$root/generated/wifi/openbsd-stack-1.log"
for run in $(seq 2 "$runs"); do
	tail -n 2 "$root/generated/wifi/openbsd-stack-$run.log"
done
exit $status
