#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
#
# The display state under Linux, for the HDMI work (docs/HARDWARE-BRINGUP.md,
# "State dump"; HDMI round 14). The mmiotrace only shows the CPU's register
# accesses; what the SMU and the DMCUB firmware set in the display block is
# only visible in the state. This reads every register of regs-state.txt
# (made by scripts/hw-trace/state-regs.py, the same list R5's dump reads)
# from BAR5 through sysfs, read only, while amdgpu shows its picture on the
# HDMI monitor, twice 5 s apart (counters move, the rest should not), and
# saves amdgpu's own view: the DTN log (every pipe as amdgpu sees it), the
# DRM state, the clock and firmware info, dmesg.
#
# Boot the Linux stick's normal entry (amdgpu loads), wait until the HDMI
# monitor shows the console, then:
#   mount /dev/disk/by-label/R5TRACE /mnt && bash /mnt/state.sh
# Writes /mnt/state/. PCI address for the 5625U.
set -u
PCI=0000:04:00.0
DIR=$(dirname "$0")
OUT=$DIR/state
mkdir -p "$OUT"
exec > >(tee "$OUT/run.txt") 2>&1
echo "R5 state $(date -u) kernel $(uname -r)"
cat /proc/cmdline
if ! lsmod | grep -q '^amdgpu'; then
	echo "WARNING: amdgpu is not loaded; boot the normal entry, not the trace entry"
fi
cat /sys/class/drm/card*-HDMI-A-1/status 2>/dev/null | sed 's/^/HDMI-A-1: /'

dump() {
	python3 - "$DIR/regs-state.txt" "$1" "$PCI" <<'PY'
import mmap, os, sys
regs = [l.split() for l in open(sys.argv[1]) if l.strip()]
path = "/sys/bus/pci/devices/%s/resource5" % sys.argv[3]
fd = os.open(path, os.O_RDONLY | os.O_SYNC)
m = mmap.mmap(fd, 0x80000, mmap.MAP_SHARED, mmap.PROT_READ)
with open(sys.argv[2], "w") as f:
	for name, off in regs:
		o = int(off, 16)
		v = int.from_bytes(m[o:o + 4], "little")
		f.write("%s 0x%05x 0x%08x\n" % (name, o, v))
print("%d registers -> %s" % (len(regs), sys.argv[2]))
PY
}

echo "== state 1"
dump "$OUT/linux-state-1.txt"
sleep 5
echo "== state 2 (5 s later)"
dump "$OUT/linux-state-2.txt"

mountpoint -q /sys/kernel/debug || mount -t debugfs none /sys/kernel/debug
D=""
for d in /sys/kernel/debug/dri/*; do
	[ -e "$d/amdgpu_regs" ] && D="$d"
done
echo "amdgpu debugfs: ${D:-none}"
if [ -n "$D" ]; then
	cat "$D/amdgpu_dm_dtn_log" > "$OUT/dtn_log.txt" 2>&1
	cat "$D/state" > "$OUT/drm_state.txt" 2>&1
	cat "$D/amdgpu_pm_info" > "$OUT/pm_info.txt" 2>&1
	cat "$D/amdgpu_firmware_info" > "$OUT/firmware_info.txt" 2>&1
	cat "$D/amdgpu_dm_dmub_fw_state" > "$OUT/dmub_fw_state.txt" 2>&1
	ls "$D" > "$OUT/debugfs-list.txt"
fi
for c in /sys/class/drm/card*-*; do
	echo "$(basename "$c") $(cat "$c/status" 2>/dev/null) $(cat "$c/enabled" 2>/dev/null)"
done > "$OUT/connectors.txt"
dmesg > "$OUT/dmesg.txt"
sync
echo "done. Type: poweroff"
