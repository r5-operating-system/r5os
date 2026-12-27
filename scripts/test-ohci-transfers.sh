#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of the transfers of the OHCI driver (issue #5893):
# scripts/usb-host/ohci/ohci_test.cpp. It reads one unchanged Haiku header from
# the Haiku tree and changes nothing there. A few seconds.
#
#   scripts/test-ohci-transfers.sh          this tree: must pass
#   scripts/test-ohci-transfers.sh <dir>    ohci.cpp and ohci.h from <dir>
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
haiku=${HAIKU:-$HOME/r5os/haiku}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
sources=${1:-$root/distro/kernel/src/add-ons/kernel/busses/usb}
mkdir -p "$out/test" "$out/stubs/bus" "$out/stubs/util"
cp "$sources/ohci.cpp" "$sources/ohci.h" \
	"$haiku/src/add-ons/kernel/busses/usb/ohci_hardware.h" \
	"$root/scripts/usb-host/ohci/usb_private.h" \
	"$root/scripts/usb-host/ohci/ohci_test.cpp" "$out/test/"
cp "$root/scripts/usb-host/usb_private.h" "$out/"
# the kernel headers of ohci.cpp: usb_private.h has what it needs of them
for header in module.h bus/PCI.h USB3.h KernelExport.h lock.h util/AutoLock.h; do
	: > "$out/stubs/$header"
done
g++ -std=c++17 -g -w -fpermissive -fno-strict-aliasing -I"$out/stubs" \
	-I"$out/test" -o "$out/ohci_test" "$out/test/ohci_test.cpp"
timeout 60 "$out/ohci_test"
