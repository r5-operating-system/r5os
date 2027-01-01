#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of the USB network drivers when a notification ends with a stall
# (issue #6194): scripts/usb-host/net/net_test.cpp. It copies a few headers from
# the Haiku tree and changes nothing there. Under a minute.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
haiku=${HAIKU:-$HOME/r5os/haiku}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
stubs="$out/stubs"
mkdir -p "$stubs/usb" "$stubs/drivers/usb" "$stubs/util" "$stubs/net" \
	"$stubs/sys"
cp "$root/scripts/usb-host/stack/kernel_stubs.h" "$stubs/"
for header in SupportDefs.h iovec.h OS.h KernelExport.h Drivers.h bus_manager.h \
	device_manager.h module.h util/kernel_cpp.h net/if_media.h sys/sockio.h; do
	echo '#include "kernel_stubs.h"' > "$stubs/$header"
done
cat > "$stubs/net/if_media.h" <<'EOF'
enum { IFM_AVALID = 1, IFM_ACTIVE = 2, IFM_ETHER = 0x20, IFM_FDX = 0x100000,
	IFM_FULL_DUPLEX = IFM_FDX, IFM_10_T = 3, IFM_100_TX = 6, IFM_1000_T = 16 };
EOF
cat > "$stubs/ether_driver.h" <<'EOF'
#include "kernel_stubs.h"
#define B_DEVICE_NOT_FOUND -3000
#define B_NOT_ALLOWED -3001
#define EAGAIN -3002
#define EISCONN -3003
#define ENOTCONN -3004
enum { SIOCGIFSTATS = 8900 };
struct ifreq_stats { struct { uint64 packets, errors, bytes, multicast_packets,
	dropped; } receive, send; uint32 collisions; };
enum { ETHER_GETADDR = 9800, ETHER_INIT, ETHER_NONBLOCK, ETHER_ADDMULTI,
	ETHER_REMMULTI, ETHER_SETPROMISC, ETHER_GETFRAMESIZE, ETHER_SET_LINK_STATE_SEM,
	ETHER_GET_LINK_STATE, ETHER_SEND_NET_BUFFER, ETHER_RECEIVE_NET_BUFFER };
struct ether_link_state { uint32 media; uint32 quality; uint64 speed; };
EOF
os="$haiku/headers/os/drivers"
cp "$os/USB3.h" "$os/USB_spec.h" "$os/USB_rle.h" "$os/USB_isochronous.h" \
	"$stubs/"
cp "$os/usb/"USB_*.h "$stubs/usb/"
cp "$os/usb/"USB_*.h "$stubs/drivers/usb/"
ether=src/add-ons/kernel/drivers/network/ether
status=0
for name in ecm/ECM ncm/NCM rndis/RNDIS; do
	driver="$out/$(dirname "$name")"
	class=$(basename "$name")Device
	mkdir "$driver"
	for file in "$class.cpp" "$class.h" Driver.h; do
		for tree in "$root/distro/kernel" "$root/distro/rest" "$haiku"; do
			[ -f "$tree/$ether/usb_$(dirname "$name")/$file" ] || continue
			cp "$tree/$ether/usb_$(dirname "$name")/$file" "$driver/"
			break
		done
	done
	g++ -std=c++17 -g -w -fpermissive -fsanitize=address -I"$stubs" \
		-I"$driver" -DDEVICE="$class" -DDEVICE_FILE="\"$class.cpp\"" \
		-o "$driver/test" "$root/scripts/usb-host/net/net_test.cpp" -lpthread
	timeout 60 "$driver/test" || status=1
done
exit $status
