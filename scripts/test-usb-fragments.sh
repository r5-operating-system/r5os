#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of the transfers of the UHCI, OHCI and EHCI drivers (issue #5893):
# scripts/usb-host/fragments. It reads the headers that R5 did not change from
# the Haiku tree and changes nothing there. Under a minute.
#
#   scripts/test-usb-fragments.sh          this tree: must pass
#   scripts/test-usb-fragments.sh <dir>    the drivers that are in <dir>
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
haiku=${HAIKU:-$HOME/r5os/haiku}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
sources=${1:-$root/distro/kernel/src/add-ons/kernel/busses/usb}
mkdir -p "$out/test" "$out/stubs/bus" "$out/stubs/util"
cp "$root/scripts/usb-host/fragments/"* "$out/test/"
cp "$root/scripts/usb-host/usb_private.h" "$out/"
# the kernel headers of the drivers: usb_private.h has what they need of them
for header in module.h bus/PCI.h USB3.h KernelExport.h lock.h util/AutoLock.h \
	driver_settings.h; do
	: > "$out/stubs/$header"
done
failed=0
for driver in uhci ohci ehci; do
	[ -f "$sources/$driver.cpp" ] || continue
	echo "$driver"
	cp "$sources/$driver.cpp" "$sources/$driver.h" "$out/test/"
	# R5 has its own copy of this header for EHCI
	header=$root/distro/kernel/src/add-ons/kernel/busses/usb/${driver}_hardware.h
	[ -f "$header" ] \
		|| header=$haiku/src/add-ons/kernel/busses/usb/${driver}_hardware.h
	cp "$header" "$out/test/"
	g++ -std=c++17 -g -w -fpermissive -fno-strict-aliasing -I"$out/stubs" \
		-I"$out/test" -o "$out/${driver}_test" "$out/test/${driver}_test.cpp"
	timeout 60 "$out/${driver}_test" || failed=1
done
exit $failed
