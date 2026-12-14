#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Capture what Linux does with Intel Gen 9 graphics (step T of
# docs/design/INTEL-GPU-PLAN.md; method in docs/HARDWARE-BRINGUP.md).
# First written for the ThinkPad X1 Carbon Gen 8 (8086:9b41, Comet Lake GT2).
#
# Boot the trace stick (make-trace-stick.sh, Arch Linux ISO) and add to the
# kernel line:  modprobe.blacklist=i915,iwlwifi,btusb log_buf_len=16M
# (i915 is loaded later under the trace; no Wi-Fi or Bluetooth, so no MAC
# address or network name reaches the logs). Then:
#   mount -L R5TRACE /mnt && bash /mnt/intel.sh
#
# 1. Installs the offline packages from /mnt/pkgs after checking each
#    signature (ANV, vulkan-tools, intel-gpu-tools, strace).
# 2. Before i915: lspci, PCI config space, a read-only list of render
#    registers through resource0, intel_reg dump.
# 3. mmiotrace while i915 loads, with the DRM debug messages on.
# 4. After i915: the same registers, intel_reg dump, i915's debugfs, its
#    parameters.
# 5. ANV: vulkaninfo, strace of vulkaninfo and of vkcube on the display,
#    INTEL_DEBUG=bat of three vkcube frames.
# 6. Last, after everything is saved: one render engine reset through
#    debugfs (i915_wedged), and dmesg after it. Skip it with "noreset".
# Everything goes to /mnt/out-intel/. Read-only towards the GPU until i915
# loads, apart from step 6.
set -u
OUT=/mnt/out-intel
mkdir -p "$OUT"
exec > >(tee "$OUT/run.txt") 2>&1
RESET=yes
[ "${1:-}" = noreset ] && RESET=no
PCI=0000:00:02.0
DEV=/sys/bus/pci/devices/$PCI
echo "R5 Intel GPU capture $(date -u), kernel $(uname -r)"
cat /proc/cmdline
if lsmod | grep -q '^i915 '; then
	echo "STOP: i915 is already loaded. Reboot and add"
	echo "  modprobe.blacklist=i915,iwlwifi,btusb log_buf_len=16M"
	echo "to the kernel line."
	exit 1
fi
echo "GPU: $(cat $DEV/vendor) $(cat $DEV/device) revision $(cat $DEV/revision)"

# 1. Offline packages.
echo "== packages"
if [ -d /mnt/pkgs ]; then
	# archiso's pacman-init waits for time-sync.target, which never comes
	# without a network (X1, 11 Dec 2026: the script hung here). Make the
	# keyring directly instead of waiting for that service.
	if ! systemctl is-active --quiet pacman-init.service; then
		echo "making the pacman keyring (about a minute)"
		timeout 300 pacman-key --init > "$OUT/pacman-key.txt" 2>&1
		timeout 300 pacman-key --populate archlinux >> "$OUT/pacman-key.txt" 2>&1
	fi
	bad=0
	for p in /mnt/pkgs/*.pkg.tar.zst; do
		if ! timeout 60 pacman-key --verify "$p.sig" "$p" >/dev/null 2>&1; then
			echo "BAD SIGNATURE: $p"
			bad=1
		fi
	done
	if [ $bad = 0 ]; then
		echo "signatures ok, installing"
		timeout 600 pacman -U --noconfirm --needed /mnt/pkgs/*.pkg.tar.zst \
			> "$OUT/pacman.txt" 2>&1 || echo "pacman -U failed: see pacman.txt"
	else
		echo "packages not installed: a signature did not check"
	fi
else
	echo "no /mnt/pkgs"
fi
pacman -Q vulkan-intel vulkan-icd-loader vulkan-tools libdrm intel-gpu-tools \
	strace linux > "$OUT/versions.txt" 2>&1
cat "$OUT/versions.txt"

# Read-only register list through resource0 (4-byte reads).
read_regs() {
	python3 - "$DEV/resource0" "$1" <<'PY'
import mmap, os, sys
regs = [("FORCEWAKE_RENDER_GEN9", 0xa278), ("FORCEWAKE_GT_GEN9", 0xa188),
	("FORCEWAKE_MEDIA_GEN9", 0xa270), ("FORCEWAKE_ACK_RENDER_GEN9", 0xd84),
	("FORCEWAKE_ACK_GT_GEN9", 0x130044), ("FORCEWAKE_ACK_MEDIA_GEN9", 0xd88),
	("RCS_RING_TAIL", 0x2030), ("RCS_RING_HEAD", 0x2034),
	("RCS_RING_START", 0x2038), ("RCS_RING_CTL", 0x203c),
	("RCS_RESET_CTL", 0x20d0), ("RCS_HWS_PGA", 0x2080),
	("RCS_EXECLIST_STATUS_LO", 0x2234), ("RCS_EXECLIST_STATUS_HI", 0x2238),
	("RCS_PDP0_LDW", 0x2270), ("RCS_PDP0_UDW", 0x2274),
	("RCS_RING_MODE", 0x229c), ("RCS_TIMESTAMP", 0x2358),
	("RCS_CONTEXT_STATUS_PTR", 0x23a0), ("GEN6_GDRST", 0x941c),
	("GEN8_MASTER_IRQ", 0x44200)]
for b in range(4):
	for n, o in (("IMR", 0x44304), ("IIR", 0x44308), ("IER", 0x4430c)):
		regs.append(("GEN8_GT_%s(%d)" % (n, b), o + 0x10 * b))
for i in range(8):
	regs.append(("RCS_FORCE_TO_NONPRIV(%d)" % i, 0x24d0 + 4 * i))
for i in range(64):
	regs.append(("GEN9_GFX_MOCS(%d)" % i, 0xc800 + 4 * i))
for i in range(32):
	regs.append(("GEN9_LNCFCMOCS(%d)" % i, 0xb020 + 4 * i))
# Fuse and topology registers, named only by offset here.
for o in (0x9120, 0x9134, 0x9138, 0x913c):
	regs.append(("FUSE_%05x" % o, o))
fd = os.open(sys.argv[1], os.O_RDONLY | os.O_SYNC)
size = os.fstat(fd).st_size or 0x200000
m = mmap.mmap(fd, min(size, 0x200000), mmap.MAP_SHARED, mmap.PROT_READ)
words = memoryview(m).cast("I")
with open(sys.argv[2], "w") as f:
	for name, off in regs:
		line = "%-26s 0x%06x = 0x%08x" % (name, off, words[off // 4])
		f.write(line + "\n")
print("read %d registers" % len(regs))
PY
}

# 2. Before i915.
echo "== before i915"
lspci -vvnn -s ${PCI#0000:} > "$OUT/lspci-gpu.txt" 2>&1
lspci -nn > "$OUT/lspci.txt" 2>&1
lspci -xxxx -s ${PCI#0000:} > "$OUT/pci-config.txt" 2>&1
echo "enable $(cat $DEV/enable)" >> "$OUT/pci-config.txt"
cat /proc/iomem > "$OUT/iomem.txt" 2>/dev/null
read_regs "$OUT/regs-before.txt"
command -v intel_reg >/dev/null \
	&& timeout 120 intel_reg dump > "$OUT/intel_reg-before.txt" 2>&1
dmesg > "$OUT/dmesg-before.txt"

# 3. mmiotrace while i915 loads.
mountpoint -q /sys/kernel/debug || mount -t debugfs none /sys/kernel/debug
T=/sys/kernel/tracing
mountpoint -q $T || mount -t tracefs none $T
modprobe drm 2>/dev/null
[ -w /sys/module/drm/parameters/debug ] \
	&& echo 0x1e > /sys/module/drm/parameters/debug
echo 0 > $T/tracing_on
echo > $T/trace
mode=none
if grep -qw mmiotrace $T/available_tracers; then
	echo 65536 > $T/buffer_size_kb
	echo mmiotrace > $T/current_tracer
	mode=mmiotrace
fi
echo "trace mode: $mode" | tee "$OUT/trace-mode.txt"
cat $T/trace_pipe > "$OUT/trace.txt" &
PIPE=$!
echo 1 > $T/tracing_on
echo "== modprobe i915"
modprobe i915 || echo "modprobe i915 failed: $?"
sleep 30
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

# 4. After i915.
echo "== after i915"
read_regs "$OUT/regs-after.txt"
command -v intel_reg >/dev/null \
	&& timeout 120 intel_reg dump > "$OUT/intel_reg-after.txt" 2>&1
grep -r . /sys/module/i915/parameters/ > "$OUT/i915-parameters.txt" 2>/dev/null
D=""
for d in /sys/kernel/debug/dri/*; do
	[ -e "$d/i915_capabilities" ] && D="$d"
done
echo "i915 debugfs: ${D:-none}"
if [ -n "$D" ]; then
	mkdir -p "$OUT/debugfs"
	(cd "$D" && find . -maxdepth 4 -type f) | grep -v '/crc/' | sort \
		> "$OUT/debugfs-list.txt"
	while read -r f; do
		mkdir -p "$OUT/debugfs/$(dirname "$f")"
		timeout 10 cat "$D/$f" > "$OUT/debugfs/$f" 2>&1
	done < "$OUT/debugfs-list.txt"
fi
dmesg > "$OUT/dmesg-i915.txt"
sync

# 5. ANV.
echo "== ANV"
vulkaninfo > "$OUT/vulkaninfo.txt" 2>&1
vulkaninfo --summary > "$OUT/vulkaninfo-summary.txt" 2>&1
grep -m3 -i "deviceName\|driverInfo" "$OUT/vulkaninfo-summary.txt"
timeout 60 strace -f -tt -v -X verbose -e trace=openat,ioctl,mmap,munmap,close \
	-o "$OUT/strace-vulkaninfo.txt" vulkaninfo --summary > /dev/null 2>&1
timeout 90 strace -f -tt -v -X verbose -e trace=openat,ioctl,mmap,munmap,close \
	-o "$OUT/strace-vkcube.txt" vkcube --wsi display --c 120 \
	> "$OUT/vkcube.txt" 2>&1
echo "vkcube exit $?"
INTEL_DEBUG=bat timeout 60 vkcube --wsi display --c 3 > "$OUT/vkcube-bat.txt" 2>&1
echo "vkcube bat exit $?"
dmesg > "$OUT/dmesg-anv.txt"
sync

# 6. One render engine reset.
if [ $RESET = yes ] && [ -n "$D" ] && [ -w "$D/i915_wedged" ]; then
	echo "== render engine reset"
	echo 1 > "$D/i915_wedged"
	sleep 5
	timeout 10 cat "$D/i915_error_state" > "$OUT/error-state.txt" 2>&1
	dmesg > "$OUT/dmesg-reset.txt"
	vulkaninfo --summary > "$OUT/vulkaninfo-after-reset.txt" 2>&1
fi
dmesg > "$OUT/dmesg.txt"
sync
du -sh "$OUT"
echo "done. Type: poweroff"
