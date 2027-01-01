#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of the USB bus manager when a device goes away while somebody uses
# it (issue #6167): scripts/usb-host/stack/stack_test.cpp. It copies a few
# headers from the Haiku tree and changes nothing there. Under a minute.
#
#   scripts/test-usb-stack.sh          this tree: must pass
#   scripts/test-usb-stack.sh <dir>    files that are in <dir> replace ours
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
haiku=${HAIKU:-$HOME/r5os/haiku}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
usb=src/add-ons/kernel/bus_managers/usb
files="BusManager Device Hub Interface Object Pipe Stack Transfer usb"
for file in $files; do
	source="$root/distro/kernel/$usb/$file.cpp"
	[ -f "$source" ] || source="$haiku/$usb/$file.cpp"
	cp "$source" "$out/"
done
cp "$root/distro/kernel/$usb/usb_private.h" \
	"$root/distro/rest/$usb/usbspec_private.h" "$out/"
hid=src/add-ons/kernel/drivers/input
for file in hid_shared/HIDCollection hid_shared/HIDDataTypes \
	hid_shared/HIDParser hid_shared/HIDReport hid_shared/HIDReportItem \
	hid_shared/ProtocolHandler hid_shared/R5HIDReports hid_shared/DeviceList \
	hid_shared/JoystickProtocolHandler \
	usb_hid/Driver usb_hid/HIDDevice hid_shared/HIDWriter \
	usb_hid/QuirkyDevices; do
	for name in "$file.h" "$file.cpp"; do
		case $name in
			# the test has what is needed of these
			*/ProtocolHandler.cpp) continue ;;
			*/QuirkyDevices.cpp) continue ;;
		esac
		for tree in "$root/distro/kernel" "$root/distro/rest" "$haiku"; do
			[ -f "$tree/$hid/$name" ] || continue
			cp "$tree/$hid/$name" "$out/"
			break
		done
	done
done
[ $# -eq 0 ] || cp "$1"/* "$out/"
cp "$root/scripts/usb-host/stack/"* "$out/"

stubs="$out/stubs"
mkdir -p "$stubs/bus" "$stubs/usb" "$stubs/util" "$stubs/vm" "$stubs/fs"
for header in SupportDefs.h ByteOrder.h OS.h KernelExport.h Drivers.h \
	bus_manager.h iovec.h lock.h device_manager.h module.h kernel.h \
	boot_device.h kdevice_manager.h condition_variable.h util/kernel_cpp.h \
	util/AutoLock.h util/iovec_support.h vm/vm.h fs/devfs.h InterfaceDefs.h; do
	echo '#include "kernel_stubs.h"' > "$stubs/$header"
done
os="$haiku/headers/os"
cp "$os/drivers/USB3.h" "$os/drivers/USB_spec.h" "$os/drivers/USB_rle.h" \
	"$os/drivers/USB_isochronous.h" "$os/support/Referenceable.h" "$stubs/"
cp "$os/drivers/bus/USB.h" "$stubs/bus/"
cp "$os/drivers/usb/USB_hub.h" "$os/drivers/usb/USB_massbulk.h" \
	"$root/distro/kernel/headers/os/drivers/usb/R5USBSpeed.h" "$stubs/usb/"
cp "$os/drivers/usb/"USB_hid*.h "$stubs/usb/"
cp "$haiku/headers/private/drivers/lendian_bitfield.h" \
	"$root/distro/game/headers/private/device/joystick_driver.h" "$stubs/"
cp "$haiku/headers/private/kernel/util/Vector.h" "$stubs/util/"
cp "$os/support/StackOrHeapArray.h" \
	"$root/distro/kernel/headers/private/kernel/r5_usb.h" \
	"$root/distro/kernel/headers/private/kernel/r5_sleep.h" "$stubs/"
cp "$haiku/src/kits/support/Referenceable.cpp" "$out/"
cd "$out"
g++ -std=c++17 -g -w -fpermissive -fno-strict-aliasing -Istubs -I. \
	-o stack_test *.cpp -lpthread
timeout 120 ./stack_test
