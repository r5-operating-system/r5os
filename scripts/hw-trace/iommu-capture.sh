#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# The Linux reference capture for the AMD IOMMU (AMD-Vi), issue #4719.
# Stick card and the reasons for every item: docs/design/IOMMU-RESEARCH.md,
# section 7. Boot the Arch Linux live stick (one boot per mode), then:
#   mount -L R5TRACE /mnt
#   bash /mnt/iommu.sh
# The mode comes from the kernel command line: amd_iommu=off gives "off",
# iommu=pt gives "pt", otherwise "translated". Everything goes to
# <stick>/iommu/<mode>/, with PASS, FAIL or SKIP per item in status.txt.
#
# Read only towards the hardware: files under /sys and /proc, the IOMMU
# registers through /dev/mem (needs iomem=relaxed on the command line while
# Linux owns them) and two display registers through the GPU's resource5.
# Nothing is written to a device. If state-dump.py and regs-state.txt (the
# 30 Nov display state dump, generated/hdmi-logs/round-7-linux/) are next to
# this script, the whole display state is read as well.
set -u
DIR=$(cd "$(dirname "$0")" && pwd)
CMD=$(cat /proc/cmdline 2>/dev/null)
case " $CMD " in
	*" amd_iommu=off "*) MODE=off ;;
	*" iommu=pt "*) MODE=pt ;;
	*) MODE=translated ;;
esac
OUT=$DIR/iommu/$MODE
# A second run of the same mode keeps the first one.
[ -e "$OUT" ] && OUT=$DIR/iommu/$MODE-$(date +%H%M%S)
mkdir -p "$OUT" || { echo "FAIL: cannot write $OUT"; exit 1; }
exec > >(tee "$OUT/run.txt") 2>&1
STATUS=$OUT/status.txt
: > "$STATUS"

status() {
	# status PASS|FAIL|SKIP item note
	printf '%-4s %-14s %s\n' "$1" "$2" "$3" | tee -a "$STATUS"
	sync "$STATUS" 2>/dev/null || sync
}

echo "R5 IOMMU capture $(date -u) kernel $(uname -r) mode $MODE"
echo "out: $OUT"
[ "$(id -u)" = 0 ] || echo "WARNING: not root; most items will fail"

# 1. Command line and kernel config.
echo "$CMD" > "$OUT/cmdline.txt"
note=""
case " $CMD " in *" iomem=relaxed "*) ;; *) note=" (no iomem=relaxed)" ;; esac
status PASS cmdline "mode $MODE$note"
if [ -r /proc/config.gz ]; then
	zcat /proc/config.gz | grep -E 'IOMMU|DEVMEM|MMIOTRACE|IRQ_REMAP|DMA_' \
		> "$OUT/kconfig.txt"
	status PASS kconfig "$(wc -l < "$OUT/kconfig.txt") lines"
else
	status FAIL kconfig "no /proc/config.gz"
fi

# 2. The IVRS table, raw and decoded.
IVRS=/sys/firmware/acpi/tables/IVRS
BASES=""
if [ -r "$IVRS" ] && cat "$IVRS" > "$OUT/ivrs.bin" && [ -s "$OUT/ivrs.bin" ]; then
	od -A x -t x1z -v "$OUT/ivrs.bin" > "$OUT/ivrs-hex.txt"
	status PASS ivrs-raw "$(wc -c < "$OUT/ivrs.bin") bytes"
	if command -v acpidump > /dev/null; then
		acpidump -n IVRS > "$OUT/ivrs-acpidump.txt" 2>&1
	fi
	if python3 "$DIR/ivrs-decode.py" "$OUT/ivrs.bin" > "$OUT/ivrs-decoded.txt" 2>&1
	then
		BASES=$(python3 "$DIR/ivrs-decode.py" --bases "$OUT/ivrs.bin")
		status PASS ivrs-decoded "MMIO base(s): $(echo $BASES)"
	else
		status FAIL ivrs-decoded "see ivrs-decoded.txt"
	fi
else
	status FAIL ivrs-raw "cannot read $IVRS"
	status FAIL ivrs-decoded "no table"
fi

# 3. dmesg, all of it and the IOMMU lines.
dmesg > "$OUT/dmesg.txt" 2>&1
grep -E 'AMD-Vi|iommu|IOMMU|IVRS|DMAR|PPR|GA log' "$OUT/dmesg.txt" \
	> "$OUT/dmesg-iommu.txt"
vi=$(grep -c 'AMD-Vi' "$OUT/dmesg.txt")
case $MODE in
	translated) want='Default domain type: Translated' ;;
	pt) want='Default domain type: Passthrough' ;;
	off) want='' ;;
esac
if [ ! -s "$OUT/dmesg.txt" ]; then
	status FAIL dmesg "empty"
elif [ "$MODE" = off ]; then
	status PASS dmesg "$vi AMD-Vi lines (off: 0 expected)"
elif [ "$vi" -gt 0 ] && grep -q "$want" "$OUT/dmesg.txt"; then
	status PASS dmesg "$vi AMD-Vi lines, '$want'"
else
	status FAIL dmesg "$vi AMD-Vi lines, '$want' not found"
fi
faults=$(grep -c 'IO_PAGE_FAULT\|Event logged' "$OUT/dmesg.txt")
status PASS event-log "$faults event lines in dmesg (data, not a failure)"

# 4. The IOMMU PCI function: config space with its capability.
IDEV=""
for d in /sys/bus/pci/devices/*; do
	[ "$(cat "$d/vendor" 2>/dev/null)" = 0x1022 ] || continue
	[ "$(cat "$d/class" 2>/dev/null)" = 0x080600 ] && IDEV=$d && break
done
lspci -nnk > "$OUT/lspci.txt" 2>&1
if [ -n "$IDEV" ]; then
	cat "$IDEV/config" > "$OUT/iommu-pci-config.bin" 2>/dev/null
	lspci -vvvnn -xxxx -s "${IDEV##*/}" > "$OUT/lspci-iommu.txt" 2>&1
	n=$(wc -c < "$OUT/iommu-pci-config.bin")
	if [ "$n" -ge 256 ]; then
		status PASS pci-config "${IDEV##*/}, $n bytes"
	else
		status FAIL pci-config "${IDEV##*/}, only $n bytes (root needed)"
	fi
else
	status FAIL pci-config "no AMD IOMMU function (class 0806) found"
fi

# 5. Linux's own view: cap and features (extended feature register).
: > "$OUT/sysfs-amd-iommu.txt"
for f in /sys/class/iommu/*/amd-iommu/*; do
	[ -f "$f" ] && echo "$f: $(cat "$f" 2>&1)" >> "$OUT/sysfs-amd-iommu.txt"
done
if [ -s "$OUT/sysfs-amd-iommu.txt" ]; then
	status PASS sysfs-iommu "$(wc -l < "$OUT/sysfs-amd-iommu.txt") values"
elif [ "$MODE" = off ]; then
	status SKIP sysfs-iommu "off: Linux registers no IOMMU"
else
	status FAIL sysfs-iommu "no /sys/class/iommu/*/amd-iommu"
fi

# 6. The IOMMU registers (MMIO), read only, at the base(s) from the IVRS.
#    Offsets from the AMD IOMMU specification (48882). In "off" this is the
#    state the firmware hands over, which R5 meets today.
read_mmio() {
	python3 - "$1" "$2" <<'PY'
import mmap, os, struct, sys
base = int(sys.argv[1], 16)
regs = [
	(0x0000, 'DEVICE_TABLE_BASE'), (0x0008, 'COMMAND_BUFFER_BASE'),
	(0x0010, 'EVENT_LOG_BASE'), (0x0018, 'CONTROL'),
	(0x0020, 'EXCLUSION_BASE'), (0x0028, 'EXCLUSION_LIMIT'),
	(0x0030, 'EXTENDED_FEATURE'), (0x0038, 'PPR_LOG_BASE'),
	(0x0040, 'HW_EVENT_UPPER'), (0x0048, 'HW_EVENT_LOWER'),
	(0x0050, 'HW_EVENT_STATUS'), (0x00e0, 'GA_LOG_BASE'),
	(0x00e8, 'GA_LOG_TAIL_ADDR'), (0x01a0, 'EXTENDED_FEATURE_2'),
	(0x2000, 'COMMAND_BUFFER_HEAD'), (0x2008, 'COMMAND_BUFFER_TAIL'),
	(0x2010, 'EVENT_LOG_HEAD'), (0x2018, 'EVENT_LOG_TAIL'),
	(0x2020, 'STATUS'), (0x2030, 'PPR_LOG_HEAD'), (0x2038, 'PPR_LOG_TAIL'),
	(0x2040, 'GA_LOG_HEAD'), (0x2048, 'GA_LOG_TAIL'),
]
fd = os.open('/dev/mem', os.O_RDONLY | os.O_SYNC)
m = mmap.mmap(fd, 0x4000, mmap.MAP_SHARED, mmap.PROT_READ, offset=base)
v = {}
with open(sys.argv[2], 'w') as f:
	f.write('IOMMU MMIO at 0x%x\n' % base)
	for off, name in regs:
		lo, hi = struct.unpack_from('<II', m, off)
		v[name] = lo | hi << 32
		f.write('%-22s 0x%04x = 0x%016x\n' % (name, off, v[name]))
	c, s = v['CONTROL'], v['STATUS']
	f.write('\nCONTROL: IommuEn %d, EventLogEn %d, EventIntEn %d, CmdBufEn %d\n'
		% (c & 1, c >> 2 & 1, c >> 3 & 1, c >> 12 & 1))
	f.write('STATUS: EventOverflow %d, EventLogInt %d, ComWaitInt %d, '
		'EventLogRun %d, CmdBufRun %d\n' % (s & 1, s >> 1 & 1, s >> 2 & 1,
		s >> 3 & 1, s >> 4 & 1))
	d = v['DEVICE_TABLE_BASE']
	f.write('device table 0x%x, %d KiB\n' % (d & 0x000ffffffffff000,
		((d & 0x1ff) + 1) * 4))
	for name in ('COMMAND_BUFFER_BASE', 'EVENT_LOG_BASE'):
		b = v[name]
		f.write('%s 0x%x, %d entries\n' % (name.lower(), b & 0x000ffffffffff000,
			1 << (b >> 56 & 0xf)))
print('CONTROL 0x%x' % v['CONTROL'])
PY
}
if [ -z "$BASES" ]; then
	status FAIL mmio "no MMIO base (IVRS missing)"
else
	n=0
	for b in $BASES; do
		if r=$(read_mmio "$b" "$OUT/mmio-$n.txt" 2> "$OUT/mmio-$n.err"); then
			rm -f "$OUT/mmio-$n.err"
			status PASS mmio "unit $n at $b: $r"
		else
			status FAIL mmio "unit $n at $b: $(tail -1 "$OUT/mmio-$n.err")$note"
		fi
		n=$((n + 1))
	done
fi

# 7. debugfs, only when the kernel has CONFIG_AMD_IOMMU_DEBUGFS.
mountpoint -q /sys/kernel/debug || mount -t debugfs none /sys/kernel/debug \
	2>/dev/null
DBG=/sys/kernel/debug/iommu/amd
if [ -d "$DBG" ]; then
	ls -R "$DBG" > "$OUT/debugfs-list.txt" 2>&1
	if [ -w "$DBG/devid" ] && [ -r "$DBG/devtbl" ]; then
		: > "$OUT/debugfs-devtbl.txt"
		for d in /sys/bus/pci/devices/*; do
			b=${d##*/}
			echo "$b" > "$DBG/devid" 2>/dev/null || continue
			echo "== $b" >> "$OUT/debugfs-devtbl.txt"
			cat "$DBG/devtbl" >> "$OUT/debugfs-devtbl.txt" 2>&1
		done
	fi
	status PASS debugfs "$(wc -l < "$OUT/debugfs-list.txt") lines"
else
	status SKIP debugfs "no $DBG (kernel without AMD_IOMMU_DEBUGFS)"
fi

# 8. IOMMU groups and the domain type per device.
printf 'group\ttype\tdevice\tid\tclass\tdriver\n' > "$OUT/groups.tsv"
g=0
for grp in /sys/kernel/iommu_groups/*; do
	[ -d "$grp" ] || continue
	g=$((g + 1))
	t=$(cat "$grp/type" 2>/dev/null || echo '?')
	for d in "$grp"/devices/*; do
		b=${d##*/}
		p=/sys/bus/pci/devices/$b
		id="$(cat "$p/vendor" 2>/dev/null):$(cat "$p/device" 2>/dev/null)"
		drv=$(basename "$(readlink "$p/driver" 2>/dev/null)" 2>/dev/null)
		printf '%s\t%s\t%s\t%s\t%s\t%s\n' "${grp##*/}" "$t" "$b" "$id" \
			"$(cat "$p/class" 2>/dev/null)" "${drv:--}" >> "$OUT/groups.tsv"
	done
done
if [ "$g" -gt 0 ]; then
	types=$(cut -f2 "$OUT/groups.tsv" | tail -n +2 | sort | uniq -c | tr -s ' ' \
		| tr '\n' ',')
	status PASS groups "$g groups; types:${types%,}"
elif [ "$MODE" = off ]; then
	status SKIP groups "off: no groups"
else
	status FAIL groups "no /sys/kernel/iommu_groups"
fi

# 9. Resources and interrupts.
cat /proc/iomem > "$OUT/iomem.txt" 2>&1
grep -iE 'AMD-Vi|iommu' /proc/interrupts > "$OUT/interrupts-iommu.txt"
if grep -q '[1-9a-f]' "$OUT/iomem.txt"; then
	status PASS iomem "$(grep -c -i iommu "$OUT/iomem.txt") IOMMU lines"
else
	status FAIL iomem "addresses hidden (root needed)"
fi

# 10. The display's rIOMMU registers, as measured on 30 Nov (#4719): BAR5
#     byte offsets 0x245bc (DCHVM_RIOMMU_CTRL0) and 0x245c0 (STAT0).
GPU=""
for d in /sys/bus/pci/devices/*; do
	[ "$(cat "$d/vendor" 2>/dev/null)" = 0x1002 ] || continue
	case $(cat "$d/class" 2>/dev/null) in 0x030000|0x038000) GPU=$d; break ;; esac
done
if [ -z "$GPU" ]; then
	status FAIL dcn-riommu "no AMD GPU"
elif ! lsmod | grep -q '^amdgpu'; then
	status FAIL dcn-riommu "amdgpu not loaded (display block may be off)"
elif r=$(python3 - "$GPU/resource5" <<'PY' 2> "$OUT/dcn-riommu.err"
import mmap, os, sys
fd = os.open(sys.argv[1], os.O_RDONLY | os.O_SYNC)
m = mmap.mmap(fd, 0x80000, mmap.MAP_SHARED, mmap.PROT_READ)
c = int.from_bytes(m[0x245bc:0x245c0], 'little')
s = int.from_bytes(m[0x245c0:0x245c4], 'little')
print('DCHVM_RIOMMU_CTRL0 0x245bc = 0x%08x' % c)
print('DCHVM_RIOMMU_STAT0 0x245c0 = 0x%08x' % s)
PY
); then
	echo "$r" > "$OUT/dcn-riommu.txt"
	rm -f "$OUT/dcn-riommu.err"
	status PASS dcn-riommu "$(echo "$r" | awk '{print $NF}' | tr '\n' ' ')(30 Nov: on 0x2 0x3, off 0 0)"
else
	status FAIL dcn-riommu "$(tail -1 "$OUT/dcn-riommu.err")"
fi
for c in /sys/class/drm/card*-*; do
	[ -e "$c/status" ] && echo "${c##*/} $(cat "$c/status" 2>/dev/null)"
done > "$OUT/connectors.txt"

# 11. The whole display state, as on 30 Nov, if those files are here.
if [ -f "$DIR/state-dump.py" ] && [ -f "$DIR/regs-state.txt" ] && [ -n "$GPU" ]
then
	sync
	if python3 "$DIR/state-dump.py" "$DIR/regs-state.txt" "$OUT/dcn-state.txt" \
		"$OUT/dcn-progress.txt" --pci "${GPU##*/}"; then
		status PASS dcn-state "$(wc -l < "$OUT/dcn-state.txt") lines"
	else
		status FAIL dcn-state "state-dump.py failed, see run.txt"
	fi
elif [ -z "$GPU" ]; then
	status SKIP dcn-state "no AMD GPU"
else
	status SKIP dcn-state "state-dump.py or regs-state.txt not on the stick"
fi

dmesg > "$OUT/dmesg-end.txt" 2>&1
sync
echo
echo "== $MODE: $(grep -c '^PASS' "$STATUS") PASS, $(grep -c '^FAIL' "$STATUS") FAIL," \
	"$(grep -c '^SKIP' "$STATUS") SKIP"
cat "$STATUS"
echo "done. Type: poweroff"
