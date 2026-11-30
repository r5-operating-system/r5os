#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
#
# The display state under Linux, for the HDMI work (docs/HARDWARE-BRINGUP.md,
# "State dump"; HDMI round 14). The mmiotrace only shows the CPU's register
# accesses; what the SMU and the DMCUB firmware set in the display block is
# only visible in the state.
#
# 1. amdgpu's own view first, each file synced at once, so a later hang
#    cannot lose it: the DTN log (every pipe as amdgpu sees it), the DMUB
#    firmware state, pm_info, firmware_info, the DRM state, dmesg.
# 2. Then state-dump.py reads regs-state.txt (from state-regs.py, the same
#    list R5's dump reads), only the blocks that are powered and clocked,
#    every register line fsynced, twice 5 s apart. A hard lock is named by
#    state/progress-<n>.txt; running this script again skips that block.
#
# The first version (30 Nov) read every instance of every block and
# hard-locked the machine.
#
# Boot the Linux stick's normal entry (amdgpu loads), wait until the HDMI
# monitor shows the console, then:
#   mount /dev/disk/by-label/R5TRACE /mnt && bash /mnt/state.sh
# Options go to state-dump.py, for example:
#   bash /mnt/state.sh --via debugfs          (through amdgpu_regs)
#   bash /mnt/state.sh --skip-block HUBP2     (skip a block by hand)
# PCI address for the 5625U.
set -u
PCI=0000:04:00.0
DIR=$(dirname "$0")
OUT=$DIR/state
mkdir -p "$OUT"
exec > >(tee -a "$OUT/run.txt") 2>&1
echo "R5 state $(date -u) kernel $(uname -r) options: $*"
cat /proc/cmdline
if ! lsmod | grep -q '^amdgpu'; then
	echo "WARNING: amdgpu is not loaded; boot the normal entry, not the trace entry"
fi
cat /sys/class/drm/card*-HDMI-A-1/status 2>/dev/null | sed 's/^/HDMI-A-1: /'

# 1. amdgpu's own view, synced file by file.
save() {
	cat "$1" > "$2" 2>&1
	sync "$2" 2>/dev/null || sync
	echo "saved $(basename "$2") ($(wc -c < "$2") bytes)"
}
mountpoint -q /sys/kernel/debug || mount -t debugfs none /sys/kernel/debug
D=""
for d in /sys/kernel/debug/dri/*; do
	[ -e "$d/amdgpu_regs" ] && D="$d"
done
echo "amdgpu debugfs: ${D:-none}"
if [ -n "$D" ] && [ ! -s "$OUT/dtn_log.txt" ]; then
	save "$D/amdgpu_dm_dtn_log" "$OUT/dtn_log.txt"
	save "$D/amdgpu_dm_dmub_fw_state" "$OUT/dmub_fw_state.txt"
	save "$D/amdgpu_pm_info" "$OUT/pm_info.txt"
	save "$D/amdgpu_firmware_info" "$OUT/firmware_info.txt"
	save "$D/state" "$OUT/drm_state.txt"
	ls "$D" > "$OUT/debugfs-list.txt"
fi
for c in /sys/class/drm/card*-*; do
	echo "$(basename "$c") $(cat "$c/status" 2>/dev/null) $(cat "$c/enabled" 2>/dev/null)"
done > "$OUT/connectors.txt"
dmesg > "$OUT/dmesg.txt"
sync

# 2. The registers, powered and clocked blocks only, line by line.
for n in 1 2; do
	echo "== state $n"
	python3 "$DIR/state-dump.py" "$DIR/regs-state.txt" \
		"$OUT/linux-state-$n.txt" "$OUT/progress-$n.txt" --pci "$PCI" "$@"
	sync
	[ $n = 1 ] && sleep 5
done
dmesg > "$OUT/dmesg.txt"
sync
echo "done. Type: poweroff"
