#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of large transfers on XHCI (issue #6220):
# scripts/usb-host/xhci/xhci_test.cpp. It takes the functions that queue, finish
# and cancel a transfer from xhci.cpp, and one header from the Haiku tree, and
# changes nothing there. Under a minute.
#
#   scripts/test-xhci-fragments.sh          this tree: must pass
#   scripts/test-xhci-fragments.sh <dir>    the xhci.cpp and xhci.h in <dir>
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
haiku=${HAIKU:-$HOME/r5os/haiku}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
usb=$root/distro/kernel/src/add-ons/kernel/busses/usb
sources=${1:-$usb}
for file in "$usb/xhci_hardware.h" "$haiku/headers/private/util/DoublyLinkedList.h" \
	"$root/scripts/usb-host/usb_private.h" "$root/scripts/usb-host/xhci/"*; do
	tr -d '\r' < "$file" > "$out/$(basename "$file")"
done
for header in SupportDefs.h KernelExport.h debug.h module.h bus/PCI.h USB3.h \
	lock.h util/AutoLock.h; do
	mkdir -p "$out/$(dirname "$header")"
	: > "$out/$header"
done

for name in "struct xhci_td" "struct xhci_endpoint"; do
	tr -d '\r' < "$sources/xhci.h" \
		| awk -v name="$name" 'index($0, name) == 1 && /{$/ { on = 1 }
			on { print } on && /^};/ { exit }'
done > "$out/structs.inc"
for name in xhci_error_string xhci_error_status XHCI::_TakeTransfers \
	XHCI::_EndTransfers XHCI::_FreeDescriptors XHCI::CancelQueuedTransfers \
	XHCI::_LinkDescriptorLocked XHCI::_LinkDescriptorForPipe \
	XHCI::_UnlinkDescriptorForPipe XHCI::HandleTransferComplete \
	XHCI::FinishTransfers; do
	tr -d '\r' < "$sources/xhci.cpp" \
		| awk -v name="$name(" 'index($0, name) == 1 { print last; on = 1 }
			on { print } on && /^}/ { found = 1; exit } { last = $0 }
			END { exit !found }' || { echo "no $name" >&2; exit 1; }
done > "$out/functions.inc"

g++ -std=c++17 -g -w -fpermissive -I"$out" -o "$out/test" "$out/xhci_test.cpp"
timeout 60 "$out/test"
