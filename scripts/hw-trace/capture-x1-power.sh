#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Capture what Linux tells the firmware about the processors, and the
# HWP and thermal registers, idle and under load (issue #5614, the X1
# Carbon Gen 8 freeze; method in docs/HARDWARE-BRINGUP.md). R5's own
# lines to compare with: "R5 ACPI:", "R5 HWP" and "R5 thermal:" in the
# syslog (docs/POWER.md, "ACPI processor handshake").
#
# Boot the trace stick (make-trace-stick.sh, Arch Linux ISO) and add to the
# kernel line, so Linux logs the processor _OSC and _PDC it evaluates:
#   dyndbg="file drivers/acpi/acpi_processor.c +p; file drivers/acpi/processor_pdc.c +p; file drivers/acpi/bus.c +p" log_buf_len=16M modprobe.blacklist=iwlwifi,btusb,e1000e,r8152,cdc_ether
# (no Wi-Fi, Bluetooth or Ethernet, so no MAC address or network name
# reaches the logs; the dmesg copies are filtered as well). Then:
#   mount -L R5TRACE /mnt && bash /mnt/capture-x1-power.sh
#
# 1. The ACPI tables: acpidump when it is there, and the raw tables from
#    /sys/firmware/acpi/tables in any case. MSDM (the Windows product key)
#    and SLIC are left out of both.
# 2. dmesg (the platform and processor _OSC/_PDC lines), the CPU flags
#    that decide Linux's capability word, intel_pstate's state. MAC and
#    IPv6 addresses and lines that name an SSID are taken out of every
#    dmesg copy.
# 3. The MSRs of every CPU, idle: 0xce, 0x19b, 0x19c, 0x1a0, 0x1a2, 0x1aa,
#    0x1b0, 0x1b1, 0x1b2, 0x1fc, 0x770 to 0x777. rdmsr (msr-tools) when it
#    is there, otherwise /dev/cpu/N/msr directly.
# 4. The same under load: one busy loop per CPU for LOAD_SECONDS (default
#    120), the MSRs every 10 s, then idle again. The loops stop when the
#    script ends, also on Ctrl+C.
# Only reads registers; writes nothing to the hardware. Everything goes to
# $OUT (default /mnt/out-x1-power/).
set -u
OUT=${OUT:-/mnt/out-x1-power}
LOAD_SECONDS=${LOAD_SECONDS:-120}
mkdir -p "$OUT"
exec > >(tee "$OUT/run.txt") 2>&1
echo "R5 X1 power capture $(date -u), kernel $(uname -r)"
cat /proc/cmdline
CPUS=$(ls -d /sys/devices/system/cpu/cpu[0-9]* | sed 's,.*/cpu,,' | sort -n)
pids=""
stop_load() {
	[ -n "$pids" ] && kill $pids 2> /dev/null
	pids=""
}
trap stop_load EXIT
trap 'stop_load; exit 130' INT TERM

# dmesg without MAC addresses, IPv6 addresses and network names
clean_dmesg() {
	dmesg | grep -aiv 'ssid' | sed -E \
		-e 's/([0-9a-fA-F]{2}[:-]){5}[0-9a-fA-F]{2}/xx:xx:xx:xx:xx:xx/g' \
		-e 's/([0-9a-fA-F]{1,4}:){7}[0-9a-fA-F]{1,4}/<ipv6>/g' \
		-e 's/[0-9a-fA-F]{0,4}(:[0-9a-fA-F]{1,4})*::([0-9a-fA-F]{1,4}(:[0-9a-fA-F]{1,4})*)?(\/[0-9]+)?/<ipv6>/g'
}
MSRS="0xce 0x19b 0x19c 0x1a0 0x1a2 0x1aa 0x1b0 0x1b1 0x1b2 0x1fc 0x770 0x771 0x772 0x773 0x774 0x775 0x776 0x777"

# 1. ACPI tables
echo "== ACPI tables"
mkdir -p "$OUT/acpi"
if command -v acpidump > /dev/null; then
	# one block per table, from its "SIG @ 0x..." line to the blank line
	acpidump 2>&1 | awk '
		/^[A-Z0-9_!]{4} @ 0x/ { skip = ($1 == "MSDM" || $1 == "SLIC") }
		!skip { print }
		/^[[:space:]]*$/ { skip = 0 }
	' > "$OUT/acpi/acpidump.txt" && echo "acpidump: ok (without MSDM and SLIC)"
else
	echo "acpidump: not installed, raw tables only"
fi
if [ -d /sys/firmware/acpi/tables ]; then
	mkdir -p "$OUT/acpi/raw"
	(cd /sys/firmware/acpi/tables \
		&& find . -type f ! -name 'MSDM*' ! -name 'SLIC*' \
			-exec cp --parents {} "$OUT/acpi/raw" \; 2> /dev/null)
	find "$OUT/acpi/raw" \( -name 'MSDM*' -o -name 'SLIC*' \) -delete
	ls -lR "$OUT/acpi/raw" > "$OUT/acpi/raw-list.txt"
	echo "raw tables: $(find "$OUT/acpi/raw" -type f | wc -l) files"
fi

# 2. What Linux negotiated, and why
echo "== dmesg"
clean_dmesg > "$OUT/dmesg-boot.txt"
grep -aiE '_OSC|_PDC|proc_cap|processor|intel_pstate|HWP|thermal|throttl' \
	"$OUT/dmesg-boot.txt" > "$OUT/dmesg-osc.txt"
cat "$OUT/dmesg-osc.txt"
echo "== CPU"
grep -m1 'model name' /proc/cpuinfo
grep -m1 -E '^(cpu family|model|stepping|microcode)' /proc/cpuinfo
# The flags of arch_acpi_set_proc_cap_bits(): est, acpi, hwp, monitor;
# FreeBSD's: hwp_notify
flags=$(grep -m1 '^flags' /proc/cpuinfo)
for f in est acpi tm tm2 hwp hwp_notify hwp_act_window hwp_epp hwp_pkg_req \
		monitor pln pts dtherm ida; do
	case " ${flags#*: } " in
		*" $f "*) echo "flag $f: yes" ;;
		*) echo "flag $f: no" ;;
	esac
done
echo "== intel_pstate"
for f in /sys/devices/system/cpu/intel_pstate/*; do
	[ -f "$f" ] && echo "$(basename "$f"): $(cat "$f" 2> /dev/null)"
done
for f in scaling_driver scaling_governor energy_performance_preference \
		scaling_min_freq scaling_max_freq cpuinfo_max_freq base_frequency; do
	p=/sys/devices/system/cpu/cpu0/cpufreq/$f
	[ -f "$p" ] && echo "cpu0 $f: $(cat "$p")"
done
grep -E 'TRM|THR' /proc/interrupts

# 3. and 4. MSRs
modprobe msr 2> /dev/null
read_msr() {
	# read_msr <cpu> <msr>: the value in hex, or "-" when the CPU refuses
	# it. Without msr-tools: the MSR number is the byte offset in
	# /dev/cpu/N/msr.
	local value
	if command -v rdmsr > /dev/null; then
		value=$(rdmsr -p "$1" -0 "$2" 2> /dev/null) || value=-
	else
		value=$(dd if="/dev/cpu/$1/msr" bs=8 count=1 skip=$(( $2 )) \
			iflag=skip_bytes 2> /dev/null | od -An -tx8 | tr -d ' ')
		[ -n "$value" ] || value=-
	fi
	echo "$value"
}
dump_msrs() {
	# dump_msrs <name>: one line per CPU
	local file="$OUT/msr-$1.txt"
	echo "# $(date -u +%T) $1" >> "$file"
	for cpu in $CPUS; do
		line="cpu $cpu"
		for m in $MSRS; do
			line="$line $m=$(read_msr "$cpu" "$m")"
		done
		echo "$line" >> "$file"
	done
	tail -n "$(echo "$CPUS" | wc -w)" "$file"
}
echo "== MSRs idle"
dump_msrs idle

echo "== MSRs under load ($LOAD_SECONDS s)"
for cpu in $CPUS; do
	taskset -c "$cpu" bash -c 'while :; do :; done' &
	pids="$pids $!"
done
elapsed=0
while [ "$elapsed" -lt "$LOAD_SECONDS" ]; do
	sleep 10
	elapsed=$(( elapsed + 10 ))
	dump_msrs load
	grep -E 'TRM|THR' /proc/interrupts >> "$OUT/interrupts-load.txt"
done
stop_load
wait 2> /dev/null

echo "== MSRs idle after load"
sleep 10
dump_msrs after
clean_dmesg > "$OUT/dmesg-end.txt"
sync
echo "done: $OUT"
