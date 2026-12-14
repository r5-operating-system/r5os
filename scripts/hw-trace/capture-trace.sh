#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
#
# Capture what Linux amdgpu does on this hardware (docs/HARDWARE-BRINGUP.md).
# First used in Nov 2026 for the HDMI work (DCN 2.1, PCI 0000:04:00.0).
# Boot a Linux live image with amdgpu blacklisted, then:
#   mount /dev/disk/by-label/R5TRACE /mnt && bash /mnt/trace.sh
# It reads a few BAR5 registers before amdgpu, records an mmiotrace while
# amdgpu loads, reads them again, and saves dmesg and the debugfs state to
# /mnt/out/. The PCI address and register list below are for that GPU;
# change them for other hardware. Read-only towards the GPU until amdgpu loads.
set -u
OUT=/mnt/out
mkdir -p "$OUT"
exec > >(tee "$OUT/run.txt") 2>&1
PCI=0000:04:00.0
echo "R5 trace $(date -u) kernel $(uname -r)"
cat /proc/cmdline
lspci -nnk -s ${PCI#0000:} > "$OUT/lspci.txt" 2>&1
lspci -vvnn > "$OUT/lspci-all.txt" 2>&1

# 1. The display registers before amdgpu (BAR5 through sysfs, read only).
read_bar5() {
	python3 - "$1" <<'PY'
import mmap, os, sys
path = "/sys/bus/pci/devices/0000:04:00.0/resource5"
regs = [("MP1_C2PMSG_90", 0x58a68), ("DC_PINSTRAPS", 0x17500),
	("OTG0_CONTROL", 0x14004), ("DMCUB_CNTL", 0x19d80),
	("DENTIST_DISPCLK_CNTL", 0x00490)]
fd = os.open(path, os.O_RDONLY | os.O_SYNC)
m = mmap.mmap(fd, 0x80000, mmap.MAP_SHARED, mmap.PROT_READ)
with open(sys.argv[1], "w") as f:
	for name, off in regs:
		v = int.from_bytes(m[off:off + 4], "little")
		line = "%-22s 0x%05x = 0x%08x" % (name, off, v)
		print(line)
		f.write(line + "\n")
PY
}
echo "== before amdgpu"
lsmod | grep -q '^amdgpu' && echo "WARNING: amdgpu already loaded (boot the R5 trace entry)"
read_bar5 "$OUT/before.txt"

# 2. Trace amdgpu's register access while it loads.
mountpoint -q /sys/kernel/debug || mount -t debugfs none /sys/kernel/debug
T=/sys/kernel/tracing
mountpoint -q $T || mount -t tracefs none $T
echo 0 > $T/tracing_on
echo > $T/trace
mode=none
if grep -qw mmiotrace $T/available_tracers; then
	echo 65536 > $T/buffer_size_kb
	echo mmiotrace > $T/current_tracer
	mode=mmiotrace
elif echo ':mod:amdgpu' >> $T/set_event 2>/dev/null; then
	echo 65536 > $T/buffer_size_kb
	mode=events
fi
echo "trace mode: $mode"
echo "$mode" > "$OUT/trace-mode.txt"
cat $T/trace_pipe > "$OUT/trace.txt" &
PIPE=$!
echo 1 > $T/tracing_on
echo "== modprobe amdgpu"
modprobe amdgpu || echo "modprobe amdgpu failed: $?"
sleep 20
echo 0 > $T/tracing_on
sleep 2
# The tracer cannot change while trace_pipe is still open (EBUSY).
kill $PIPE 2>/dev/null
wait $PIPE 2>/dev/null
for i in 1 2 3 4 5; do
	echo nop > $T/current_tracer 2>/dev/null && break
	sleep 1
done
sync
echo "trace lines: $(wc -l < "$OUT/trace.txt")"

# 3. After amdgpu.
echo "== after amdgpu"
read_bar5 "$OUT/after.txt"
D=""
for d in /sys/kernel/debug/dri/*; do
	[ -e "$d/amdgpu_regs" ] && D="$d"
done
echo "amdgpu debugfs: ${D:-none}"
if [ -n "$D" ]; then
	cat "$D/amdgpu_firmware_info" > "$OUT/firmware_info.txt" 2>&1
	cat "$D/amdgpu_pm_info" > "$OUT/pm_info.txt" 2>&1
	cat "$D/amdgpu_discovery" > "$OUT/discovery.bin" 2>/dev/null
	ls "$D" > "$OUT/debugfs-list.txt"
fi
ls /sys/class/drm > "$OUT/drm-connectors.txt"
for e in /sys/class/drm/card*-*/edid; do
	n=$(basename "$(dirname "$e")")
	s=$(stat -c %s "$e" 2>/dev/null || echo 0)
	echo "$n $(cat "$(dirname "$e")/status") edid $s bytes" >> "$OUT/connectors.txt"
done
dmesg > "$OUT/dmesg.txt"
sync
echo "done. Type: poweroff"
