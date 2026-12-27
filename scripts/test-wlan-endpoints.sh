#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of the endpoints that the USB Wi-Fi drivers from FreeBSD get (issue
# #6229): scripts/usb-host/wlan/endpoint_test.cpp. It takes the tables from the
# real drivers. It reads the Haiku tree and changes nothing there. A few seconds.
#
#   scripts/test-wlan-endpoints.sh          this tree: must pass
#   scripts/test-wlan-endpoints.sh <file>   another usb.cpp
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
haiku=${HAIKU:-$HOME/r5os/haiku}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
layer=src/libs/compat/freebsd_network
tr -d '\r' < "${1:-$root/distro/kernel/$layer/usb.cpp}" > "$out/usb.cpp"
cp "$root/scripts/usb-host/wlan/"* "$out/"

stubs="$out/stubs"
mkdir -p "$stubs/sys" "$stubs/dev/usb"
for header in sys/condvar.h sys/mutex.h sys/systm.h sys/taskqueue.h \
	sys/priority.h sys/malloc.h device.h bus_manager.h iovec.h \
	KernelExport.h SupportDefs.h OS.h ByteOrder.h Drivers.h; do
	echo '#include "fbsd_stubs.h"' > "$stubs/$header"
done
cp "$haiku/$layer/compat/dev/usb/"*.h "$stubs/dev/usb/"
os="$haiku/headers/os/drivers"
cp "$os/USB3.h" "$os/USB_spec.h" "$os/USB_rle.h" "$os/USB_isochronous.h" \
	"$root/distro/kernel/headers/private/kernel/r5_usb.h" "$stubs/"

# the tables, with their enums; the callbacks are never called
wlan="$haiku/src/add-ons/kernel/drivers/network/wlan"
{
	echo '#include "fbsd_stubs.h"'
	echo '#include <dev/usb/usb.h>'
	echo '#include <dev/usb/usbdi.h>'
	echo '#define RUN_MAX_TXSZ 4096'
	echo '#define RUN_MAX_RXSZ 4096'
	echo '#define ZYD_MAX_TXBUFSZ 4096'
	echo '#define ZYX_MAX_RXBUFSZ 4096'
	echo 'struct zyd_cmd { char data[64]; };'
	for name in ralinkwifi/dev/usb/wlan/if_runvar.h:RUN_BULK_TX_BE \
		zydwifi1211/dev/usb/wlan/if_zydreg.h:ZYD_BULK_WR; do
		echo 'enum {'
		tr -d '\r' < "$wlan/${name%:*}" \
			| sed -n "/^[[:space:]]*${name#*:},/,/^};/p"
	done
	for name in ralinkwifi/dev/usb/wlan/if_run.c:run_config \
		zydwifi1211/dev/usb/wlan/if_zyd.c:zyd_config; do
		tr -d '\r' < "$wlan/${name%:*}" \
			| sed -n "/^static const struct usb_config ${name#*:}\[/,/^};/p" \
			> "$out/table"
		sed -n 's/.*\.callback = \([a-z0-9_]*\),.*/static void \1(struct usb_xfer* xfer, usb_error_t error) {}/p' \
			"$out/table"
		cat "$out/table"
	done
	echo 'const struct usb_config* gRunConfig = run_config;'
	echo 'const int gRunCount = RUN_N_XFER;'
	echo 'const struct usb_config* gZydConfig = zyd_config;'
	echo 'const int gZydCount = ZYD_N_TRANSFER;'
} > "$out/tables.c"
cd "$out"
gcc -g -w -Istubs -I. -c -o tables.o tables.c
g++ -std=c++17 -g -w -fpermissive -Istubs -I. -o endpoint_test \
	endpoint_test.cpp tables.o
timeout 60 ./endpoint_test
