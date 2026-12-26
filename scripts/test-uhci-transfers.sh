#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of the transfer lists of the UHCI driver (issues #5885 and #6167):
# scripts/usb-host/uhci_test.cpp. It reads two unchanged Haiku headers from
# the Haiku tree and changes nothing there. A few seconds.
#
#   scripts/test-uhci-transfers.sh          this tree: must pass
#   scripts/test-uhci-transfers.sh <dir>    uhci.cpp and uhci.h from <dir>
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
haiku=${HAIKU:-$HOME/r5os/haiku}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
sources=${1:-$root/distro/kernel/src/add-ons/kernel/busses/usb}
cp "$sources/uhci.cpp" "$sources/uhci.h" \
	"$haiku/src/add-ons/kernel/busses/usb/uhci_hardware.h" \
	"$root/scripts/usb-host/usb_private.h" \
	"$root/scripts/usb-host/uhci_test.cpp" "$out/"
# the kernel headers of uhci.cpp: usb_private.h has what it needs of them
mkdir -p "$out/stubs/bus" "$out/stubs/util"
for header in module.h bus/PCI.h USB3.h KernelExport.h lock.h util/AutoLock.h; do
	: > "$out/stubs/$header"
done
g++ -std=c++17 -g -w -fpermissive -fno-strict-aliasing -I"$out/stubs" -I"$out" \
	-o "$out/uhci_test" "$out/uhci_test.cpp"
timeout 60 "$out/uhci_test"
