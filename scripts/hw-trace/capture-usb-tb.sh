#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Capture what Linux does with the USB controllers of a Thunderbolt 3
# laptop (issue #5261, ThinkPad X1 Carbon Gen 8: PCH xHCI 8086:02ed,
# Alpine Ridge xHCI 8086:15d4). docs/HARDWARE-BRINGUP.md is the method.
#
# Boot the trace stick (make-trace-stick.sh, Arch Linux ISO) from a USB-C
# port, with "copytoram" on the kernel line, then:
#   mount -L R5TRACE /mnt && cp /mnt/usb-tb.sh /tmp/ && umount /mnt
#   bash /tmp/usb-tb.sh A
# The argument names the run (A: normal boot, B: booted with
# module_blacklist=thunderbolt,intel_wmi_thunderbolt, C: "Thunderbolt BIOS
# Assist Mode" Enabled in the firmware, booted with pci=earlydump and
# dyndbg="file drivers/pci/* +p", issue #5274).
#
# 1. Saves lspci, lsusb, dmesg, the ACPI tables, the xHCI registers and
#    every PORTSC from debugfs, and the Thunderbolt state.
# 2. Replays R5's start on the Thunderbolt xHCI: unbind it from xhci_hcd
#    and bind it again while the stick stays plugged in, with the xHCI and
#    USB core debug messages on and an mmiotrace of the probe. That is the
#    controller reset with a device attached that R5 does at boot. Only
#    with copytoram, because the live system's own stick is on it.
# 3. Copies everything to the R5TRACE partition, out-<run>/.
set -u
RUN=${1:-A}
XHCI_ID=${2:-8086:15d4}
OUT=/tmp/r5usb/out-$RUN
mkdir -p "$OUT"
exec > >(tee "$OUT/run.txt") 2>&1
echo "R5 USB/Thunderbolt capture, run $RUN, $(date -u), kernel $(uname -r)"
cat /proc/cmdline

mountpoint -q /sys/kernel/debug || mount -t debugfs none /sys/kernel/debug

find_pci() {
	local vendor=0x${1%%:*} device=0x${1##*:} d
	for d in /sys/bus/pci/devices/*; do
		if [ "$(cat "$d/vendor")" = "$vendor" ] \
				&& [ "$(cat "$d/device")" = "$device" ]; then
			basename "$d"
			return
		fi
	done
}

# Registers and ports of every xHCI, from debugfs (read only).
save_xhci() {
	local tag=$1 x p
	for x in /sys/kernel/debug/usb/xhci/*; do
		[ -d "$x" ] || continue
		p=$(basename "$x")
		{
			for r in "$x"/reg-*; do
				echo "== $(basename "$r")"
				cat "$r"
			done
			for port in "$x"/ports/port*; do
				echo "$(basename "$port") $(cat "$port/portsc")"
			done
		} > "$OUT/xhci-$p-$tag.txt" 2>&1
	done
}

# 1. The machine as Linux sees it.
lspci -nnvvv > "$OUT/lspci-vvv.txt" 2>&1
lspci -tvnn > "$OUT/lspci-tree.txt" 2>&1
# Bus numbers and windows Linux gave the bridges (#5274). Boot with
# "pci=earlydump" and 'dyndbg="file drivers/pci/* +p"' on the kernel line:
# dmesg-boot.txt then has the config space as the firmware left it (the
# "config space:" dumps, before Linux changed anything) and every
# "scanning [bus ..] behind bridge, pass" and "bridge window" line.
lspci -nnxxxx > "$OUT/lspci-xxxx.txt" 2>&1
cat /proc/iomem > "$OUT/iomem.txt" 2>&1
cat /proc/ioports > "$OUT/ioports.txt" 2>&1
dmesg | grep -E 'pci_bus 0000|behind bridge|bridge window|reconfiguring|\
unusable|extended by|bus numbers|hpbussize' > "$OUT/dmesg-pci.txt" 2>&1
lsusb -t > "$OUT/lsusb-tree.txt" 2>&1
lsusb -v > "$OUT/lsusb-v.txt" 2>&1
lsmod > "$OUT/lsmod.txt"
dmesg > "$OUT/dmesg-boot.txt"
mkdir -p "$OUT/acpi"
cp /sys/firmware/acpi/tables/DSDT /sys/firmware/acpi/tables/SSDT* \
	/sys/firmware/acpi/tables/DMAR "$OUT/acpi/" 2>/dev/null
for d in /sys/bus/pci/devices/*; do
	[ -e "$d/firmware_node/path" ] || continue
	echo "$(basename "$d") $(cat "$d/vendor"):$(cat "$d/device")" \
		"$(cat "$d/firmware_node/path")" \
		"power $(cat "$d/power_state" 2>/dev/null)"
done > "$OUT/pci-acpi-paths.txt"
for p in /sys/bus/usb/devices/*/*-port*; do
	[ -d "$p" ] || continue
	echo "$(basename "$p")" \
		"$(cat "$p/firmware_node/path" 2>/dev/null)" \
		"connect_type $(cat "$p/connect_type" 2>/dev/null)" \
		"D0 $(ls "$p/firmware_node/power_resources_D0" 2>/dev/null \
			| tr '\n' ' ')"
done > "$OUT/usb-port-acpi.txt"
ls -l /sys/bus/thunderbolt/devices/ > "$OUT/thunderbolt.txt" 2>&1
for f in /sys/bus/thunderbolt/devices/domain*/security \
		/sys/bus/thunderbolt/devices/*/authorized; do
	[ -e "$f" ] && echo "$f $(cat "$f")" >> "$OUT/thunderbolt.txt"
done
ls -d /sys/bus/wmi/devices/86CCFD48-205E-4A77-9C48-2021CBEDE341* \
	>> "$OUT/thunderbolt.txt" 2>&1
save_xhci before

# 2. The controller reset with the stick attached, as R5 does it.
PCI=$(find_pci "$XHCI_ID")
echo "Thunderbolt xHCI $XHCI_ID: ${PCI:-not present}"
if [ -z "$PCI" ]; then
	echo "skipping the rebind: the controller is not there"
elif ! grep -qw copytoram /proc/cmdline; then
	echo "skipping the rebind: boot with copytoram (the live stick is on it)"
else
	echo 'module xhci_hcd +p' > /sys/kernel/debug/dynamic_debug/control
	echo 'module xhci_pci +p' > /sys/kernel/debug/dynamic_debug/control
	echo 'module usbcore +p' > /sys/kernel/debug/dynamic_debug/control
	T=/sys/kernel/tracing
	mountpoint -q $T || mount -t tracefs none $T
	echo 0 > $T/tracing_on
	echo > $T/trace
	echo 65536 > $T/buffer_size_kb
	mode=none
	if grep -qw mmiotrace $T/available_tracers; then
		echo mmiotrace > $T/current_tracer
		mode=mmiotrace
	fi
	echo "trace mode: $mode"
	dmesg -C
	echo "$PCI" > /sys/bus/pci/drivers/xhci_hcd/unbind
	sleep 2
	cat $T/trace_pipe > "$OUT/trace.txt" &
	PIPE=$!
	echo 1 > $T/tracing_on
	echo "== bind $PCI"
	echo "$PCI" > /sys/bus/pci/drivers/xhci_hcd/bind
	sleep 15
	echo 0 > $T/tracing_on
	sleep 2
	# The tracer cannot change while trace_pipe is still open (EBUSY).
	kill $PIPE 2>/dev/null
	wait $PIPE 2>/dev/null
	for i in 1 2 3 4 5; do
		echo nop > $T/current_tracer 2>/dev/null && break
		sleep 1
	done
	echo "trace lines: $(wc -l < "$OUT/trace.txt")"
	dmesg > "$OUT/dmesg-rebind.txt"
	grep -E 'Get port status|warm|CAS|Cold|new .*USB device|port power' \
		"$OUT/dmesg-rebind.txt" | head -40
	lsusb -t > "$OUT/lsusb-tree-after.txt" 2>&1
	save_xhci after
fi

# 3. Back to the stick.
for i in $(seq 1 30); do
	[ -e /dev/disk/by-label/R5TRACE ] && break
	sleep 1
done
sync
if mount -L R5TRACE /mnt; then
	mkdir -p "/mnt/out-$RUN"
	cp -r "$OUT"/. "/mnt/out-$RUN/"
	sync
	umount /mnt
	echo "saved to R5TRACE:/out-$RUN. Type: poweroff"
else
	echo "R5TRACE did not come back; the files are in $OUT"
fi
