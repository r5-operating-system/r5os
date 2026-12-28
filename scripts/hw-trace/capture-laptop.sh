#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Linux reference capture for the laptop groups of
# docs/design/AIROS-FEATURES.md: 5 sleep, wake and power, 6 Intel laptops,
# 7 touchpads, 8 audio, 10 Bluetooth LE multi-link. The plan, what each step
# records and why, is docs/design/AIROS-HW-CAPTURE.md; the method is
# docs/HARDWARE-BRINGUP.md.
#
# The same command on every laptop. Boot the stick from make-laptop-stick.sh
# with this added to the kernel line:
#   copytoram log_buf_len=16M modprobe.blacklist=amdgpu,i915
# (the gpu step loads the graphics driver itself, under the trace), then:
#   mount -L R5TRACE /mnt && bash /mnt/laptop.sh
# Optional words: nofold, notouch, nogpu, novideo, nokeys, noaudio, nobt,
# nosleep, nolong, noxhci skip that step; "only gpu sleep long" runs only the steps
# named (and the inventory). What the gpu, sleep and long steps record for the
# sleep of R5, and why: docs/design/SLEEP-LINUX-CAPTURE.md. The fold step is
# step 0 of docs/design/TOUCH.md. The video step is A0 and I0 of
# docs/design/VIDEO-DECODE.md and has a start of its own: "only video". With it
# notrace, nofiles, nostreams, nosuspend and noplaysleep leave out one part of
# that step. What needs a person comes first, each with a
# countdown; the sleeps that wake by the clock and the battery test come last.
#
# Everything is written to /tmp first. Before every save to the stick,
# mask-capture.py masks MAC and Bluetooth addresses, network names, device
# names, serial numbers and Bluetooth key material; raw files that hold
# them (the btmon capture) stay in /tmp/r5lap/raw and never reach the stick.
# The script saves after each step and before each sleep, so a hang loses only
# the sleep it happened in.
#
# The sleep and long steps do not run in a start in which fold or gpu ran: see
# "fresh start" below. That is a second start, with "only sleep long".
# File names get "_" for ":" (the stick is FAT32).
# Saved to R5TRACE:/out-laptop-<amd|intel>-<n>/.
set -u
W=/tmp/r5lap
# Run from a copy in RAM: bash reads its script as it goes, and the stick
# is unmounted during most steps.
if [ "${R5LAP_COPY:-}" != 1 ]; then
	mkdir -p $W
	tr -d '\r' < "$0" > $W/laptop.sh
	R5LAP_COPY=1 exec bash $W/laptop.sh "$@"
fi
OUT=$W/out
RAW=$W/raw
mkdir -p "$OUT" "$RAW"
exec > >(tee -a "$RAW/run.txt") 2>&1

SKIP=" $* "
# "notouch" skips one step; "only audio sleep" runs just those (plus the
# inventory).
skip() {
	case $SKIP in
		" only "*) case $SKIP in *" $1 "*) return 1 ;; esac; return 0 ;;
		*" no$1 "*) return 0 ;;
	esac
	return 1
}
if grep -q GenuineIntel /proc/cpuinfo; then M=intel; else M=amd; fi
echo "R5 laptop capture ($M) $(date -u), kernel $(uname -r), args: $*"
cat /proc/cmdline
COPYTORAM=no
if grep -qw copytoram /proc/cmdline || [ -d /run/archiso/copytoram ]; then
	COPYTORAM=yes
fi
echo "copytoram: $COPYTORAM"
# A sleep writes more than the default log buffer holds while user space is
# frozen and cannot read it.
grep -qw 'log_buf_len=[0-9]*[MG]' /proc/cmdline \
	|| echo "WARNING: no log_buf_len=16M on the kernel line; sleep messages may be lost"
[ "$M" = intel ] && ! grep -qw 'snd_intel_dspcfg.dsp_driver=1' /proc/cmdline \
	&& echo "WARNING: no snd_intel_dspcfg.dsp_driver=1 on the kernel line; the audio step will stop"

GPU=amdgpu
PMC=amd_pmc
[ "$M" = intel ] && GPU=i915 PMC=intel_pmc_core
if { ! skip gpu || ! skip video; } && lsmod | grep -q "^$GPU "; then
	echo "STOP: $GPU is already loaded, so its start and its sleep cannot be"
	echo "traced. Restart and add to the kernel line:"
	echo "  copytoram log_buf_len=16M modprobe.blacklist=amdgpu,i915"
	echo "Or go on without that step: add the words nogpu novideo."
	exit 1
fi

# Tools to /tmp: the stick is unmounted during most steps.
if ! mountpoint -q /mnt; then
	mount -L R5TRACE /mnt || { echo "STOP: R5TRACE not found"; exit 1; }
fi
for f in laptop-tools.py mask-capture.py; do
	tr -d '\r' < "/mnt/$f" > "$W/$f" || { echo "STOP: /mnt/$f missing"; exit 1; }
done
n=1
while [ -e "/mnt/out-laptop-$M-$n" ]; do n=$((n + 1)); done
DEST=out-laptop-$M-$n
mkdir -p "/mnt/$DEST"
echo "saving to R5TRACE:/$DEST"
TOOLS="python3 $W/laptop-tools.py"

# --- helpers ---------------------------------------------------------------

mountpoint -q /sys/kernel/debug || mount -t debugfs none /sys/kernel/debug
T=/sys/kernel/tracing
mountpoint -q $T || mount -t tracefs none $T
I=$T/instances/r5lap
mkdir -p $I
echo 16384 > $I/buffer_size_kb
echo 1 > $I/tracing_on

# A phase marker in the kernel log and in the event trace.
mark() {
	echo "R5MARK $*" > /dev/kmsg
	echo "R5MARK $*" > $I/trace_marker
	echo "== $*"
}

ev_on() {
	local e=$I/events/$1
	if [ ! -e "$e/enable" ]; then
		echo "event $1: not in this kernel"
		return
	fi
	[ -n "${2:-}" ] && echo "$2" > "$e/filter"
	echo 1 > "$e/enable"
}

ev_off() {
	[ -e "$I/events/$1/enable" ] && echo 0 > "$I/events/$1/enable"
	[ -e "$I/events/$1/filter" ] && echo 0 > "$I/events/$1/filter" 2>/dev/null
	return 0
}

# Clean room: what Linux does with a CS35L41 amplifier never reaches the
# stick (docs/HARDWARE-BRINGUP.md, "Limits").
AMP='cs35l41\|cs35l56\|cirrus'

# -a: the trace has bytes that are not text. Without it grep stops at the
# first one and writes nothing more (25 Dec 2026).
dump_trace() {
	grep -avi "$AMP" $I/trace > "$1"
	echo > $I/trace
}

dyndbg() {
	echo "$1" > /sys/kernel/debug/dynamic_debug/control 2>/dev/null \
		|| echo "dyndbg not applied: $1"
}

# Read a few files; debugfs files that act when read are never listed.
catf() {
	local f
	for f in "$@"; do
		[ -r "$f" ] || continue
		echo "== $f"
		timeout 5 cat "$f" 2>&1
	done
}

# The number of the I2C adapter a device sits on (".../i2c-2/i2c-X:00" -> 2).
adapter_of() {
	sed -n 's|.*/i2c-\([0-9][0-9]*\)/[^/]*$|\1|p'
}

flush_input() {
	while read -r -t 0.1 -n 256 _; do :; done
}

# countdown <seconds> <text> [command]: until the time is over, Enter is
# pressed, or the command succeeds. The seconds go to the screen only.
countdown() {
	local left=$1 text=$2 until=${3:-false}
	while [ "$left" -gt 0 ]; do
		printf '\r>>> %3d s  %s ' "$left" "$text" > /dev/tty
		read -r -t 1 _ && break
		$until && break
		left=$((left - 1))
	done
	printf '\n' > /dev/tty
}

# A step for the person: what to do, and 60 seconds to get ready.
ask() {
	flush_input
	echo
	echo ">>> $*"
	printf '\a' > /dev/tty
	countdown 60 "to get ready. Enter starts at once."
}

# Mask, then copy to the stick.
save() {
	echo "== saving ($1)"
	# For stick-start.sh: how far this start came. Not from run.txt, which is
	# written by another process and can be a line behind.
	echo "$1" > "$OUT/last-save.txt"
	cp "$RAW/run.txt" "$OUT/run.txt"
	grep -avi "$AMP" "$RAW/kmsg.txt" > "$OUT/kmsg.txt"
	if ! python3 "$W/mask-capture.py" "$OUT" "$RAW/mask-map.json"; then
		echo "masking failed: nothing saved"
		return 1
	fi
	local i
	for i in $(seq 1 30); do
		[ -e /dev/disk/by-label/R5TRACE ] && break
		sleep 1
	done
	mountpoint -q /mnt || mount -L R5TRACE /mnt || {
		echo "R5TRACE not found; the files stay in $OUT"
		return 1
	}
	cp -ru "$OUT"/. "/mnt/$DEST/"
	sync
	umount /mnt
	echo "saved to R5TRACE:/$DEST"
}

# Power, wake and CPU state, before and after each step.
snap() {
	local d=$1 f D
	mkdir -p "$d"
	grep -r . /sys/power/suspend_stats/ > "$d/suspend_stats.txt" 2>/dev/null
	for f in state mem_sleep disk pm_wakeup_irq pm_async pm_print_times \
			pm_debug_messages; do
		echo "$f: $(cat /sys/power/$f 2>&1)"
	done > "$d/power.txt"
	(cd /sys/firmware/acpi/interrupts && grep -H . *) > "$d/gpe.txt" 2>/dev/null
	cat /sys/kernel/debug/wakeup_sources > "$d/wakeup_sources.txt" 2>/dev/null
	grep -H . /sys/devices/system/cpu/cpuidle/low_power_idle_*_residency_us \
		> "$d/residency.txt" 2>/dev/null
	# Which idle state each CPU used, and how often in a suspend to idle.
	grep -H . /sys/devices/system/cpu/cpu*/cpuidle/state*/{name,desc,latency,residency,disable,usage,time,rejected} \
		/sys/devices/system/cpu/cpu*/cpuidle/state*/s2idle/{usage,time} \
		> "$d/cpuidle.txt" 2>/dev/null
	grep -H . /sys/devices/system/cpu/cpuidle/current_* >> "$d/cpuidle.txt" 2>/dev/null
	$TOOLS pciconf > "$d/pci-config.txt" 2>&1
	for p in /sys/bus/pci/devices/*; do
		echo "$(basename "$p") $(cat "$p/power_state" 2>/dev/null)" \
			"$(cat "$p/power/runtime_status" 2>/dev/null)" \
			"wakeup=$(cat "$p/power/wakeup" 2>/dev/null)"
	done > "$d/pci-power.txt"
	cat /proc/acpi/wakeup > "$d/acpi-wakeup.txt" 2>&1
	catf /sys/kernel/debug/gpio > "$d/gpio.txt"
	grep -H . /sys/kernel/irq/*/wakeup 2>/dev/null \
		| grep enabled > "$d/irq-wakeup.txt"
	grep -H . /sys/class/power_supply/*/{type,online,status,capacity,energy_now,energy_full,charge_now,charge_full,current_now,power_now,voltage_now} \
		> "$d/battery.txt" 2>/dev/null
	date +%s.%N > "$d/clock.txt"
	cat /proc/uptime /sys/devices/system/clocksource/clocksource0/current_clocksource \
		>> "$d/clock.txt"
	catf /sys/kernel/debug/amd_pmc/s0ix_stats \
		/sys/kernel/debug/amd_pmc/smu_fw_info \
		/sys/kernel/debug/amd_pmc/amd_pmc_idlemask > "$d/pmc.txt"
	for f in slp_s0_residency_usec package_cstate_show substate_residencies \
			substate_requirements substate_status_registers \
			substate_live_status_registers lpm_latch_mode ltr_show \
			pch_ip_power_gating_status slp_s0_debug_status pll_status \
			s0ix_blocker pson_residency_usec die_c6_us_show \
			pkgc_ltr_blocker_show pkgc_blocker_residency_show; do
		catf "/sys/kernel/debug/pmc_core/$f"
	done >> "$d/pmc.txt"
	grep -r . /sys/devices/system/cpu/cpufreq/ /sys/devices/system/cpu/amd_pstate/ \
		/sys/devices/system/cpu/intel_pstate/ /sys/devices/system/cpu/cpu0/acpi_cppc/ \
		> "$d/cpufreq.txt" 2>/dev/null
	$TOOLS msr > "$d/msr.txt" 2>&1
	lsusb -t > "$d/lsusb-tree.txt" 2>&1
	cat /proc/interrupts > "$d/interrupts.txt"
	{
		ip -br link
		iw dev
		rfkill list
	} > "$d/net.txt" 2>&1
	grep -h '^N: Name=' /proc/bus/input/devices > "$d/input.txt"
	ls /sys/bus/hid/devices/ > "$d/hid.txt"
	if command -v bluetoothctl > /dev/null && [ -e /sys/class/bluetooth/hci0 ]; then
		timeout 5 bluetoothctl devices Connected > "$d/bt.txt" 2>&1
	fi
	for D in /sys/kernel/debug/dri/*; do
		catf "$D/amdgpu_pm_info" "$D/amdgpu_firmware_info" \
			"$D/i915_runtime_pm_status" "$D/i915_dmc_info" \
			"$D/i915_power_domain_info" "$D/i915_edp_psr_status" \
			"$D/i915_frequency_info" "$D/gt0/drpc" "$D/gt/drpc"
	done > "$d/gpu.txt" 2>&1
}

# What the kernel asks of the firmware and the hardware during a sleep, into
# the event trace. A probe that this kernel does not know is named in run.txt
# and left out.
probe() {
	echo "$1" >> $T/dynamic_events 2>/dev/null || echo "probe not set: $1"
}

probes_set() {
	if [ ! -d $T/events/r5 ]; then
		# Every AML method that starts, also one that another method calls:
		# its name and those of the two nodes above it. In struct
		# acpi_namespace_node the name is at 12 and the parent at 16.
		probe 'p:r5/aml acpi_ds_begin_method_execution name=+12(%di):char[4] parent=+12(+16(%di)):char[4] above=+12(+16(+16(%di))):char[4]'
		probe 'p:r5/dsm acpi_evaluate_dsm name=+12(%di):char[4] uuid=+0(%si):x8[16] rev=%dx:u64 func=%cx:u64'
		# What the firmware tells about a device: the lid, a button, WMI.
		probe 'p:r5/notify acpi_ev_queue_notify_request name=+12(%di):char[4] parent=+12(+16(%di)):char[4] value=%si:x32'
		# The registers behind the firmware: PM1, GPE, SMI, EC, and memory.
		probe 'p:r5/port_write acpi_os_write_port port=%di:x64 value=%si:x32 width=%dx:u32'
		probe 'f:r5/port_read acpi_os_read_port%return port=$arg1:x64 value=+0($arg2):x32 width=$arg3:u32'
		probe 'p:r5/mem_write acpi_os_write_memory address=%di:x64 value=%si:x64 width=%dx:u32'
		probe 'f:r5/mem_read acpi_os_read_memory%return address=$arg1:x64 value=+0($arg2):x64 width=$arg3:u32'
		probe 'p:r5/pci_write raw_pci_write domain=%di:u32 bus=%si:x32 devfn=%dx:x32 reg=%cx:x32 len=%r8:u32 value=%r9:x32'
		if [ "$M" = amd ]; then
			probe 'p:r5/smn_write amd_smn_write node=%di:u16 address=%si:x32 value=%dx:x32'
			probe 'f:r5/smn_read amd_smn_read%return node=$arg1:u16 address=$arg2:x32 value=+0($arg3):x32'
		fi
	fi
}

calls_on() {
	local e
	probes_set
	# Only here, because the module comes and goes with the gpu step.
	[ "$M" = amd ] && [ ! -d $T/events/r5/pmc_cmd ] \
		&& probe 'p:r5/pmc_cmd amd_pmc:amd_pmc_send_cmd arg=%si:x32 msg=%cx:x8 ret=%r8:x8'
	for e in $T/events/r5/*/; do
		ev_on r5/$(basename "$e")
	done
	# Not the timer, the interrupt controller, the speculation controls or the
	# segment bases: those are written all the time.
	ev_on msr/write_msr 'msr != 0x6e0 && msr != 0x48 && msr != 0x49 && (msr < 0x800 || msr > 0x8ff) && msr != 0xc0000100 && msr != 0xc0000101 && msr != 0xc0000102'
	# Admin commands only: power states and queues, no data.
	ev_on nvme/nvme_setup_cmd 'qid == 0'
	ev_on nvme/nvme_complete_rq 'qid == 0'
	ev_on irq/irq_handler_entry
	ev_on rtc/rtc_set_alarm
	ev_on rtc/rtc_read_alarm
	ev_on power/suspend_resume
	ev_on power/device_pm_callback_start
	ev_on power/device_pm_callback_end
}

calls_off() {
	local e
	for e in $T/events/r5/*/; do
		[ -d "$e" ] && ev_off r5/$(basename "$e")
	done
	for e in msr/write_msr nvme/nvme_setup_cmd nvme/nvme_complete_rq \
			irq/irq_handler_entry rtc/rtc_set_alarm rtc/rtc_read_alarm \
			power/suspend_resume power/device_pm_callback_start \
			power/device_pm_callback_end; do
		ev_off $e
	done
}

# The kernel's own messages about a sleep.
sleep_messages() {
	local p found=no
	echo 1 > /sys/power/pm_print_times
	echo 1 > /sys/power/pm_debug_messages
	# Names each device that is not in the state the firmware wants it in.
	# The module is acpi_x86 in Linux 7.3, not acpi.
	for p in /sys/module/acpi*/parameters/check_lps0_constraints; do
		[ -e "$p" ] && echo Y > "$p" && found=yes
	done
	[ $found = yes ] || echo "check_lps0_constraints: not in this kernel"
	dyndbg "file drivers/acpi/x86/s2idle.c +p"
	dyndbg "file drivers/acpi/sleep.c +p"
	dyndbg "file drivers/acpi/ec.c +p"
	dyndbg "file drivers/acpi/device_pm.c +p"
	dyndbg "file drivers/acpi/power.c +p"
	dyndbg "file drivers/pci/pci.c +p"
	dyndbg "file drivers/pci/pci-acpi.c +p"
	dyndbg "module $PMC +p"
}

# --- 0. packages and quiet services ----------------------------------------

echo "== packages"
if skip bt && skip audio && skip video; then
	echo "not needed for these steps"
elif ls /mnt/pkgs-laptop/*.pkg.tar.zst > /dev/null 2>&1; then
	# archiso's pacman-init waits for time-sync.target, which never comes
	# without a network (11 Dec 2026). Make the keyring directly.
	if ! systemctl is-active --quiet pacman-init.service; then
		echo "making the pacman keyring (about a minute)"
		timeout 300 pacman-key --init > "$RAW/pacman-key.txt" 2>&1
		timeout 300 pacman-key --populate archlinux >> "$RAW/pacman-key.txt" 2>&1
	fi
	bad=0
	for p in /mnt/pkgs-laptop/*.pkg.tar.zst; do
		if ! timeout 60 pacman-key --verify "$p.sig" "$p" > /dev/null 2>&1; then
			echo "BAD SIGNATURE: $p"
			bad=1
		fi
	done
	if [ $bad = 0 ]; then
		# The live system keeps what is installed in RAM, 256 MB by default.
		# FFmpeg and what it needs take 630 MB.
		mountpoint -q /run/archiso/cowspace \
			&& mount -o remount,size=3G /run/archiso/cowspace
		timeout 600 pacman -U --noconfirm --needed /mnt/pkgs-laptop/*.pkg.tar.zst \
			> "$OUT/pacman.txt" 2>&1 || echo "pacman -U failed: see pacman.txt"
	else
		echo "packages not installed: a signature did not check"
	fi
else
	echo "no packages on the stick (all already in the live system?)"
fi
pacman -Q linux bluez bluez-utils alsa-utils iw util-linux python \
	> "$OUT/versions.txt" 2>&1
cat "$OUT/versions.txt"
if ! skip video; then
	pacman -Q ffmpeg mesa vulkan-radeon vulkan-intel vulkan-icd-loader \
		vulkan-tools libva-utils intel-media-driver strace linux-firmware \
		> "$OUT/versions-video.txt" 2>&1
	cat "$OUT/versions-video.txt"
	cp -r /mnt/video $W/video || echo "no test videos on the stick"
fi
umount /mnt

# No scans, no network names: iwd stays off. logind leaves the lid and the
# power button to this script.
systemctl stop iwd.service 2> /dev/null
mkdir -p /run/systemd/logind.conf.d
printf '[Login]\nHandleLidSwitch=ignore\nHandlePowerKey=ignore\nHandleSuspendKey=ignore\n' \
	> /run/systemd/logind.conf.d/r5lap.conf
systemctl kill -s HUP systemd-logind 2> /dev/null
systemd-inhibit --what=handle-lid-switch:handle-power-key:handle-suspend-key \
	--mode=block --who=r5lap --why="R5 capture" sleep infinity &
INHIBIT=$!
modprobe msr 2> /dev/null
# Every marker reaches the log; debug messages stay off the screen.
echo on > /proc/sys/kernel/printk_devkmsg
dmesg -n 3

# Not cat: it stops at the first overrun (EPIPE).
$TOOLS kmsg "$RAW/kmsg.txt" &
KMSG=$!
sleep 1

# --- 1. inventory (all groups) ---------------------------------------------

mark "inventory"
d=$OUT/inventory
mkdir -p "$d/hid" "$d/pinctrl" "$OUT/acpi"
{
	echo "machine $M"
	for f in sys_vendor product_name product_version product_family \
			board_vendor board_name bios_vendor bios_version bios_date \
			chassis_type chassis_vendor; do
		echo "$f: $(cat /sys/class/dmi/id/$f 2>/dev/null)"
	done
	echo "cpus: $(nproc)"
	grep -m1 'model name' /proc/cpuinfo
	grep -m1 -E '^(cpu family|model|stepping)' /proc/cpuinfo
	grep -m1 '^flags' /proc/cpuinfo
} > "$d/machine.txt"
lspci -nnvvv > "$d/lspci.txt" 2>&1
lspci -tvnn > "$d/lspci-tree.txt" 2>&1
lsusb -t > "$d/lsusb-tree.txt" 2>&1
lsusb -v > "$d/lsusb-v.txt" 2>&1
lsmod > "$d/lsmod.txt"
cat /proc/interrupts > "$d/interrupts.txt"
cat /proc/acpi/wakeup > "$d/acpi-wakeup.txt" 2>&1
# ACPI tables: an allowlist (MSDM holds a licence key, so no "copy all").
for t in DSDT FACP FACS APIC LPIT FPDT ECDT MCFG HPET CRAT CDIT IVRS DMAR \
		SSDT*; do
	for f in /sys/firmware/acpi/tables/$t; do
		[ -f "$f" ] && cp "$f" "$OUT/acpi/$(basename "$f").dat"
	done
done
for a in /sys/bus/acpi/devices/*; do
	echo "$(basename "$a") hid=$(cat "$a/hid" 2>/dev/null)" \
		"path=$(cat "$a/path" 2>/dev/null) status=$(cat "$a/status" 2>/dev/null)" \
		"node=$(basename "$(readlink -f "$a/physical_node" 2>/dev/null)" 2>/dev/null)"
done > "$d/acpi-devices.txt"
for p in /sys/bus/pci/devices/*; do
	echo "$(basename "$p") $(cat "$p/vendor"):$(cat "$p/device")" \
		"class=$(cat "$p/class") power=$(cat "$p/power_state" 2>/dev/null)" \
		"d3cold=$(cat "$p/d3cold_allowed" 2>/dev/null)" \
		"driver=$(basename "$(readlink "$p/driver" 2>/dev/null)" 2>/dev/null)" \
		"acpi=$(cat "$p/firmware_node/path" 2>/dev/null)"
done > "$d/pci-power.txt"
for x in /sys/bus/i2c/devices/*; do
	echo "$(basename "$x") name=$(cat "$x/name" 2>/dev/null)" \
		"driver=$(basename "$(readlink "$x/driver" 2>/dev/null)" 2>/dev/null)" \
		"acpi=$(cat "$x/firmware_node/path" 2>/dev/null)" \
		"hid=$(cat "$x/firmware_node/hid" 2>/dev/null)" \
		"path=$(readlink -f "$x")"
done > "$d/i2c-devices.txt"
for s in /sys/bus/serio/devices/*; do
	echo "$(basename "$s") $(cat "$s/description" 2>/dev/null)" \
		"driver=$(basename "$(readlink "$s/driver" 2>/dev/null)" 2>/dev/null)" \
		"protocol=$(cat "$s/protocol" 2>/dev/null)" \
		"firmware_id=$(cat "$s/firmware_id" 2>/dev/null)"
done > "$d/serio.txt"
ls -l /sys/bus/rmi4/devices/ >> "$d/serio.txt" 2>&1
cat /proc/bus/input/devices > "$d/input-devices.txt"
for h in /sys/bus/hid/devices/*; do
	n=$(basename "$h" | tr : _)
	cat "$h/uevent" > "$d/hid/$n.txt"
	readlink -f "$h" >> "$d/hid/$n.txt"
	ls "$h/hidraw" >> "$d/hid/$n.txt" 2>/dev/null
	cp "$h/report_descriptor" "$d/hid/$n.rdesc" 2>/dev/null
done
for p in /sys/kernel/debug/pinctrl/*/; do
	n=$(basename "$p" | tr : _)
	catf "$p/pins" "$p/pinmux-pins" "$p/pinconf-pins" > "$d/pinctrl/$n.txt"
done
catf /sys/kernel/debug/gpio > "$d/gpio.txt"
for b in /sys/class/backlight/*; do
	echo "$(basename "$b") type=$(cat "$b/type") max=$(cat "$b/max_brightness")" \
		"brightness=$(cat "$b/brightness") actual=$(cat "$b/actual_brightness")"
done > "$d/backlight.txt" 2>&1
catf /proc/asound/cards /proc/asound/pcm > "$d/sound.txt"
mkdir -p "$OUT/sleep"
for f in state mem_sleep disk; do
	echo "$f: $(cat /sys/power/$f)"
done > "$OUT/sleep/power-states.txt"
snap "$OUT/sleep/boot"
# Which probes this kernel knows, before a step needs them.
calls_on
calls_off
echo "probes: $(ls $T/events/r5 2>/dev/null | grep -vx 'enable\|filter' | tr '\n' ' ')"
echo > $I/trace
save inventory

# --- 1a. folding a convertible (docs/design/TOUCH.md, step 0) ---------------
# Everything that may know the position, while the person folds: the switches,
# the lid, the firmware of HP (hp-wmi) and the sensors, and whether the
# keyboard and the touchpad still send. Then the same with the sensor driver
# started under mmiotrace: its registers, for the reader of the clean room.

CHASSIS=$(cat /sys/class/dmi/id/chassis_type 2>/dev/null)
if skip fold; then
	echo "fold: skipped"
elif [ "$CHASSIS" != 31 ] && [ "$CHASSIS" != 32 ]; then
	echo "fold: skipped, the firmware says this is no convertible (chassis $CHASSIS)"
else
	mark "fold"
	d=$OUT/fold
	mkdir -p "$d"
	probes_set
	# What the firmware of HP is asked, and what it answers.
	lsmod | grep -q '^hp_wmi ' && [ ! -d $T/events/r5/hp_wmi ] \
		&& probe 'f:r5/hp_wmi hp_wmi_perform_query%return query=$arg1:x32 command=$arg2:x32 value=+0($arg3):x32 in=$arg4:s32 out=$arg5:s32 ret=$retval:s32'
	for e in aml notify hp_wmi; do ev_on r5/$e; done
	dyndbg "file drivers/acpi/ec.c +p"
	dyndbg "file drivers/acpi/button.c +p"
	dyndbg "file drivers/acpi/bus.c +p"
	dyndbg "module hp_wmi +p"
	dyndbg "module wmi +p"
	{
		ls /sys/devices/platform/hp-wmi/
		for x in /sys/bus/iio/devices/iio:device*; do
			echo "== $(basename "$x") $(readlink -f "$x")"
			grep -H . "$x"/name "$x"/in_* 2>/dev/null
		done
	} > "$d/sources.txt" 2>&1
	ask "Folding, about 4 minutes in two rounds. Read this first: the picture may be upside down later. Each step has a countdown, and a beep when the next one starts. In every position: press the letter A three times and stroke the touchpad, also when they are behind the screen. Laptop = as you type. Tent = standing on its edges like a roof. Stand = the keys down on the table, the screen up. Tablet = folded flat, the screen up."
	$TOOLS record --mode fold --out "$d/session" --marker $I/trace_marker \
		--step "laptop:12:LAPTOP: press A three times, stroke the touchpad, tap the screen" \
		--step "tent:20:TENT: fold it, then press A and stroke the touchpad" \
		--step "stand:20:STAND: keys down on the table, then press A and stroke the touchpad" \
		--step "tablet:20:TABLET: fold it flat, then press A and stroke the touchpad" \
		--step "turn-left:10:TABLET: turn it a quarter to the LEFT and hold it still" \
		--step "upside-down:10:TABLET: another quarter, now UPSIDE DOWN, hold it still" \
		--step "turn-right:10:TABLET: another quarter, its RIGHT side is down now, hold it still" \
		--step "flat:10:TABLET: put it flat on the table and do not touch it" \
		--step "laptop-again:20:LAPTOP: fold it back, then press A and stroke the touchpad" \
		--step "lid:15:LID: close it, count to 3, and open it again"
	dump_trace "$d/session-trace.txt"
	save fold

	hub=no
	if ! lsmod | grep -q '^amd_sfh '; then
		echo "fold: no amd_sfh, so no second round"
	elif ! grep -qw mmiotrace $T/available_tracers; then
		echo "fold: no second round (no mmiotrace in this kernel)"
	else
		mark "fold sensor hub"
		modprobe -r amd_sfh_tabletmode 2>/dev/null
		modprobe -r amd_sfh && hub=yes \
			|| echo "fold: no second round, amd_sfh does not unload"
	fi
	if [ $hub = yes ]; then
		echo 0 > $T/tracing_on
		echo > $T/trace
		echo 1024 > $T/buffer_size_kb
		echo 32768 > $T/per_cpu/cpu0/buffer_size_kb
		echo mmiotrace > $T/current_tracer
		cat $T/trace_pipe > "$RAW/sfh-mmiotrace.txt" &
		PIPE=$!
		echo 1 > $T/tracing_on
		echo "R5MARK probe" > $T/trace_marker
		modprobe amd_sfh dyndbg=+p || echo "modprobe amd_sfh failed: $?"
		sleep 10
		{
			for x in /sys/bus/iio/devices/iio:device*; do
				echo "$(basename "$x") $(cat "$x/name")"
			done
			lsmod | grep 'sfh\|hid_sensor'
		} > "$d/sensors-again.txt" 2>&1
		ask "Second round, 1 minute: only fold, no keys."
		$TOOLS record --mode fold --out "$d/sensor-hub" --marker $T/trace_marker \
			--step "laptop:6:LAPTOP: leave it" \
			--step "tent:13:TENT: fold it and hold it still" \
			--step "stand:13:STAND: keys down on the table" \
			--step "tablet:13:TABLET: fold it flat" \
			--step "laptop-again:15:LAPTOP: fold it back"
		echo "R5MARK unload" > $T/trace_marker
		modprobe -r amd_sfh_tabletmode 2>/dev/null
		modprobe -r amd_sfh
		echo 0 > $T/tracing_on
		sleep 2
		kill $PIPE 2>/dev/null
		wait $PIPE 2>/dev/null
		for i in 1 2 3 4 5; do
			echo nop > $T/current_tracer 2>/dev/null && break
			sleep 1
		done
		echo 1024 > $T/per_cpu/cpu0/buffer_size_kb
		echo 1 > $T/tracing_on
		used_tracer="fold"
		mv "$RAW/sfh-mmiotrace.txt" "$d/sfh-mmiotrace.txt"
		echo "sensor hub: $(wc -l < "$d/sfh-mmiotrace.txt") lines"
		echo "CPUs online again: $(cat /sys/devices/system/cpu/online)"
		dump_trace "$d/sensor-hub-trace.txt"
		modprobe amd_sfh
	fi
	for e in aml notify hp_wmi; do ev_off r5/$e; done
	dyndbg "file drivers/acpi/bus.c -p"
	dyndbg "module wmi -p"
	save fold-sensors
fi

# --- 2. touchpads, touch screen, TrackPoint (group 7, group 6 i2c) ----------

if skip touch; then
	echo "touch: skipped"
else
	mark "touch"
	d=$OUT/touch
	mkdir -p "$d"
	adapters=""
	i2chid=""
	for x in /sys/bus/i2c/drivers/i2c_hid_acpi/*; do
		[ -e "$x/name" ] || continue
		i2chid="$i2chid $(basename "$x")"
		a=$(readlink -f "$x" | adapter_of)
		adapters="$adapters $a"
		echo "$(basename "$x") adapter=$a acpi=$(cat "$x/firmware_node/path" 2>/dev/null)" \
			"hid=$(cat "$x/firmware_node/hid" 2>/dev/null)" >> "$d/devices.txt"
	done
	# The SMBus companion of a Synaptics/Elan PS/2 touchpad (RMI4, i801).
	for x in /sys/bus/i2c/devices/i2c-*; do
		case $(cat "$x/name" 2>/dev/null) in
			*SMBus*) a=${x##*/i2c-}
				adapters="$adapters $a"
				echo "smbus adapter=$a $(cat "$x/name")" >> "$d/devices.txt" ;;
		esac
	done
	# An adapter that also carries a Cirrus CS35L41 amplifier is not traced:
	# R5 writes that driver clean-room (docs/HARDWARE-BRINGUP.md, "Limits").
	amps=""
	for x in /sys/bus/i2c/devices/*; do
		case "$(cat "$x/firmware_node/hid" 2>/dev/null) $(basename "$x")" in
			*CSC3551*|*CSC3556*|*CLSA0100*|*CLSA0101*)
				amps="$amps $(readlink -f "$x" | adapter_of)" ;;
		esac
	done
	filter=""
	for a in $adapters; do
		case " $amps " in
			*" $a "*) echo "adapter $a not traced: an amplifier is on it (clean room)" \
				| tee -a "$d/devices.txt"
				continue ;;
		esac
		filter="${filter:+$filter || }adapter_nr==$a"
	done
	echo "i2c-hid:${i2chid:- none}; adapters traced:${adapters:- none}"
	if [ -n "$filter" ]; then
		for e in i2c_write i2c_read i2c_reply i2c_result; do
			ev_on i2c/$e "$filter"
		done
		for e in smbus_write smbus_read smbus_reply smbus_result; do
			ev_on smbus/$e "$filter"
		done
	fi
	dyndbg "module i2c_hid +p"
	dyndbg "module i2c_hid_acpi +p"
	dyndbg "module hid_multitouch +p"
	dyndbg "module psmouse +p"
	dyndbg "module rmi_core +p"
	dyndbg "module rmi_smbus +p"
	if [ -n "$i2chid" ]; then
		mark "touch i2c-hid reload"
		modprobe -r hid_multitouch 2>/dev/null
		modprobe -r i2c_hid_acpi
		sleep 2
		modprobe i2c_hid_acpi
		sleep 3
		modprobe hid_multitouch
		sleep 5
		mark "touch i2c-hid reload done"
	fi
	AUX=""
	for s in /sys/bus/serio/devices/serio*; do
		case "$(cat "$s/description" 2>/dev/null) $(basename "$(readlink "$s/driver" 2>/dev/null)" 2>/dev/null)" in
			*AUX*psmouse*) AUX=$s; break ;;
		esac
	done
	if [ -n "$AUX" ]; then
		echo "PS/2 pointer: $AUX protocol $(cat "$AUX/protocol" 2>/dev/null)"
		# i8042 debug logs every byte; keyboard bytes stay hidden (the
		# default unmask_kbd_data=0).
		echo 1 > /sys/module/i8042/parameters/debug 2>/dev/null
		mark "touch ps2 rescan"
		echo -n rescan > "$AUX/drvctl"
		sleep 10
		mark "touch ps2 rescan done"
		echo "after rescan: protocol $(cat "$AUX/protocol" 2>/dev/null)" >> "$d/devices.txt"
	fi
	dump_trace "$d/probe-trace.txt"
	for h in /sys/bus/hid/devices/*; do
		n=$(basename "$h" | tr : _)
		cp "$h/report_descriptor" "$d/$n.rdesc" 2>/dev/null
		{ cat "$h/uevent"; readlink -f "$h"; ls "$h/hidraw" 2>/dev/null; } > "$d/$n.txt"
	done
	steps=(--step "pad-one:5:TOUCHPAD: one finger, moving"
		--step "pad-two:6:TOUCHPAD: scroll with two fingers"
		--step "pad-click:5:TOUCHPAD: click twice"
		--step "pad-palm:6:TOUCHPAD: your palm flat on it")
	if [ -n "$i2chid" ] && grep -l "$(printf '\005\015\011\004')" "$d"/*.rdesc \
			> /dev/null 2>&1; then
		steps+=(--step "screen-one:6:TOUCH SCREEN: one finger, a tap and a stroke"
			--step "screen-five:7:TOUCH SCREEN: five fingers at the same time, moving"
			--step "screen-palm:7:TOUCH SCREEN: your palm flat on it")
	fi
	grep -qi trackpoint /proc/bus/input/devices \
		&& steps+=(--step "trackpoint:6:TRACKPOINT: push it in all directions")
	ask "Touch test, less than a minute, a few short steps with a countdown."
	mark "touch session"
	$TOOLS record --mode touch --out "$d/session" --marker $I/trace_marker "${steps[@]}"
	mark "touch session done"
	dump_trace "$d/session-trace.txt"
	echo 0 > /sys/module/i8042/parameters/debug 2>/dev/null
	for e in i2c_write i2c_read i2c_reply i2c_result; do ev_off i2c/$e; done
	for e in smbus_write smbus_read smbus_reply smbus_result; do ev_off smbus/$e; done
	save touch
fi

# --- 1b. graphics and the power controller, across a sleep (sleep of R5) ----
# mmiotrace sees only registers that are mapped after it starts, so both
# drivers are loaded here. It takes the other CPUs offline; afterwards the
# drivers stay loaded for the other steps. Every phase is a file of its own,
# on the stick before the next one starts.

DEFAULT_SLEEP=$(sed 's/.*\[\(.*\)\].*/\1/' /sys/power/mem_sleep)
# The file grows in RAW and moves to OUT when it is complete. save() runs while
# the reader does, and mask-capture.py puts a new file in the place of one that
# looks like text, which an empty one does: zstd then went on writing to the
# old one, and the whole phase was gone (2-blank, 25 Dec 2026).
GROUP=gpu
gpu_reader_start() {
	PART=$1
	rm -f "$RAW/gpu.fifo"
	mkfifo "$RAW/gpu.fifo"
	zstd -q -1 < "$RAW/gpu.fifo" > "$RAW/$PART.mmio.zst" &
	ZSTD=$!
	cat $T/trace_pipe > "$RAW/gpu.fifo" &
	PIPE=$!
}
gpu_reader_stop() {
	sleep 2
	kill $PIPE 2>/dev/null
	wait $PIPE 2>/dev/null
	wait $ZSTD 2>/dev/null
	mv "$RAW/$PART.mmio.zst" "$OUT/$GROUP/$PART.mmio.zst"
	# FAT keeps even seconds only: with those, save() copies this file once.
	touch -d "@$(( $(date +%s) / 2 * 2 ))" "$OUT/$GROUP/$PART.mmio.zst"
	echo "$PART: $(zstd -dc "$OUT/$GROUP/$PART.mmio.zst" | wc -l) lines," \
		"$(zstd -dc "$OUT/$GROUP/$PART.mmio.zst" | grep -c 'LOST') times lost" \
		| tee -a "$OUT/$GROUP/parts.txt"
	dump_trace "$OUT/$GROUP/$PART.events.txt"
}
# gpu_part <name>: ends the phase, saves it and starts the next one.
gpu_part() {
	gpu_reader_stop
	gpu_reader_start "$1"
	save "$GROUP, before $1"
	mark "$GROUP $1"
	echo "R5MARK $GROUP $1" > $T/trace_marker
}
gpu_sleep() {
	echo "$1" > /sys/power/mem_sleep
	rtcwake -m mem -s 20 > "$OUT/$GROUP/$PART.result.txt" 2>&1
	echo "R5MARK $GROUP $PART resumed" > $T/trace_marker
	mark "$GROUP $PART resumed"
	echo "$DEFAULT_SLEEP" > /sys/power/mem_sleep
	sleep 12
	snap "$OUT/$GROUP/$PART.after"
}

# A connected screen that is not the built-in one.
monitor_in() {
	grep -lx connected /sys/class/drm/card*-*/status 2>/dev/null \
		| grep -qv 'eDP\|LVDS\|DSI'
}
monitor_out() { ! monitor_in; }

if skip gpu; then
	echo "gpu: skipped"
elif ! grep -qw mmiotrace $T/available_tracers; then
	echo "gpu: skipped (no mmiotrace in this kernel)"
else
	mark "gpu"
	mkdir -p "$OUT/gpu"
	if ! skip sleep; then
		echo
		echo ">>> Nothing to do for about 4 minutes, but stay near: the screen goes"
		echo ">>> dark and comes back a few times. A beep says when it is your turn."
	fi
	sleep_messages
	calls_on
	modprobe -r $PMC 2>/dev/null
	lsmod | grep -q "^$PMC " && echo "gpu: $PMC stays loaded, its registers are not traced"
	modprobe drm
	# The driver's and the display's messages (DRM_UT_DRIVER, DRM_UT_KMS).
	echo 0x6 > /sys/module/drm/parameters/debug
	echo 0 > $T/tracing_on
	echo > $T/trace
	# Everything happens on CPU 0, so only that buffer is large.
	echo 1024 > $T/buffer_size_kb
	echo 262144 > $T/per_cpu/cpu0/buffer_size_kb
	echo mmiotrace > $T/current_tracer
	gpu_reader_start 1-probe
	echo 1 > $T/tracing_on
	echo "R5MARK gpu 1-probe" > $T/trace_marker
	mark "gpu 1-probe"
	modprobe $PMC || echo "modprobe $PMC failed: $?"
	calls_on
	modprobe $GPU || echo "modprobe $GPU failed: $?"
	sleep 25
	snap "$OUT/gpu/1-probe.after"

	# The display alone: what the idle timer of the display does.
	gpu_part 2-blank
	setterm --term linux --blank force > /dev/tty 2>/dev/null
	sleep 10
	echo "R5MARK gpu 2-blank on again" > $T/trace_marker
	setterm --term linux --blank poke > /dev/tty 2>/dev/null
	sleep 5

	gpu_part 3-s2idle
	gpu_sleep s2idle
	if grep -qw deep /sys/power/mem_sleep; then
		gpu_part 4-deep
		gpu_sleep deep
	fi
	gpu_part 5-monitor
	flush_input
	echo
	echo ">>> Connect a monitor with an HDMI cable now. Without one: press Enter."
	printf '\a' > /dev/tty
	countdown 60 "to connect it. It goes on by itself." monitor_in
	if monitor_in; then
		sleep 10
		gpu_part 6-s2idle-monitor
		gpu_sleep s2idle
		echo ">>> Take the monitor's cable out again."
		printf '\a' > /dev/tty
		countdown 60 "to take it out. It goes on by itself." monitor_out
		sleep 5
	else
		echo "gpu: no monitor connected" | tee -a "$OUT/gpu/parts.txt"
	fi
	echo 0 > $T/tracing_on
	gpu_reader_stop
	for i in 1 2 3 4 5; do
		echo nop > $T/current_tracer 2>/dev/null && break
		sleep 1
	done
	used_tracer="${used_tracer:+$used_tracer and }gpu"
	echo 1024 > $T/per_cpu/cpu0/buffer_size_kb
	echo 1 > $T/tracing_on
	echo 0 > /sys/module/drm/parameters/debug
	calls_off
	rm -f "$RAW/gpu.fifo"
	echo "CPUs online again: $(cat /sys/devices/system/cpu/online)"
	for b in /sys/class/backlight/*; do
		echo "$(basename "$b") type=$(cat "$b/type") max=$(cat "$b/max_brightness")" \
			"brightness=$(cat "$b/brightness") actual=$(cat "$b/actual_brightness")"
	done > "$OUT/inventory/backlight.txt" 2>&1
	save gpu
fi

# --- 1c. playing videos with the graphics card (docs/design/VIDEO-DECODE.md) -
# Nobody has to do anything. The driver is loaded here under mmiotrace, so this
# step has a start of its own. Every part saves before the next one begins, and
# a part that fails is named in video/parts.txt and does not stop the others.
# AMD: the driver is loaded as Linux does it, with DPG. The PSP then writes the
# registers of the start, from a table that the driver fills through the memory
# window, so mmiotrace sees the table. Without DPG (pg_mask=0xffff7fff) the
# engine did not start on GC 9.3, and the driver gave up (28 Dec 2026). The last
# part tries it with static power gating off as well (bits 14 and 15): then
# Linux powers all ten parts of the engine, and not two.
# Intel: enable_guc=2 loads the HuC firmware and keeps the jobs as they are.

vlog() { echo "$*" | tee -a "$V/parts.txt"; }

vpart() {
	case $SKIP in
		*" no$1 "*) vlog "$1: left out"; return 1 ;;
	esac
	return 0
}

# vdecode <seconds> <log> <video> [output options]: one video through Vulkan.
# There is no quiet way back to the processor: without a picture on the
# graphics card hwdownload and the null output with that format both fail.
vdecode() {
	local limit=$1 log=$2 file=$3
	shift 3
	timeout -k 5 "$limit" ffmpeg -nostdin -y -v verbose -init_hw_device vulkan=vk \
		-hwaccel vulkan -hwaccel_device vk -hwaccel_output_format vulkan \
		-i "$file" -an "$@" > "$log" 2>&1
}

vlayout() { case $1 in *-10bit-*) echo p010le ;; *) echo nv12 ;; esac; }

# The checksum of each picture, without the times.
vsums() { sed -n '/^[^#]/s/.*, *//p' "$1" 2>/dev/null; }

# vcompare <part> <video>: decode, and compare with the processor's checksums.
vcompare() {
	local n want got same
	n=$(basename "$2")
	vdecode 240 "$V/$1/$n.log" "$2" \
		-vf "hwdownload,format=$(vlayout "$n")" -f framemd5 "$V/$1/$n.framemd5" \
		|| vlog "$1 $n: ffmpeg failed ($?)"
	want=$(vsums "$2.framemd5" | wc -l)
	got=$(vsums "$V/$1/$n.framemd5" | wc -l)
	same=$(paste <(vsums "$2.framemd5") <(vsums "$V/$1/$n.framemd5") \
		| awk '$1 != "" && $1 == $2' | wc -l)
	vlog "$1 $n: $same of $want pictures the same, $got decoded"
}

# What the driver says about itself; none of these files does anything.
vstate() {
	local d=$V/$1 D
	mkdir -p "$d"
	cat /proc/interrupts > "$d/interrupts.txt"
	for D in /sys/kernel/debug/dri/*; do
		[ -e "$D/name" ] || continue
		catf "$D/name" "$D/amdgpu_firmware_info" "$D/amdgpu_fence_info" \
			"$D/amdgpu_pm_info" "$D/amdgpu_sa_info" \
			"$D/i915_capabilities" "$D/i915_engine_info" "$D/i915_wa_registers" \
			"$D/i915_forcewake_domains" "$D/i915_runtime_pm_status" \
			"$D"/gt0/uc/{guc_info,huc_info,guc_registered_contexts} \
			"$D"/gt0/{engines,forcewake,drpc,frequency}
	done > "$d/driver.txt" 2>&1
}

# The ring's contents and the chip's own table, as text: the masking deletes
# binary files.
vdump() {
	local f
	for f in /sys/kernel/debug/dri/*/amdgpu_ring_vcn_* \
			/sys/kernel/debug/dri/*/amdgpu_discovery; do
		[ -r "$f" ] || continue
		timeout 10 od -A x -v -t x4 -w32 "$f" > "$V/$1/$(basename "$f").txt" 2>&1
	done
	grep -r . /sys/class/drm/card*/device/ip_discovery/ \
		> "$V/$1/ip_discovery.txt" 2>/dev/null
}

# vmeasure <name> <command...>: power and processor time while it runs.
vmeasure() {
	local name=$1 p s
	shift
	mkdir -p "$V/speed"
	(
		while :; do
			echo "$(date +%s.%N) $(head -1 /proc/stat)" \
				"$(cat /sys/class/power_supply/BAT*/power_now \
				/sys/class/power_supply/BAT*/current_now \
				/sys/class/power_supply/BAT*/voltage_now \
				/sys/class/drm/card*/device/hwmon/hwmon*/power1_* 2>/dev/null \
				| tr '\n' ' ')"
			sleep 0.5
		done > "$V/speed/$name.power.txt"
	) &
	p=$!
	"$@"
	s=$?
	kill $p 2>/dev/null
	wait $p 2>/dev/null
	return $s
}

vevents_on() {
	local e
	for e in $T/events/r5/*/; do
		case $(basename "$e") in smu_*|psp_*|vcn_*|huc_*|guc_*) ev_on r5/$(basename "$e") ;; esac
	done
	if [ "$M" = amd ]; then
		for e in amdgpu_iv amdgpu_cs_ioctl amdgpu_sched_run_job amdgpu_vm_grab_id \
				amdgpu_vm_flush amdgpu_device_wreg; do
			ev_on amdgpu/$e
		done
	else
		for e in i915_request_queue i915_request_add i915_request_retire i915_reg_rw; do
			ev_on i915/$e
		done
	fi
}

vevents_off() {
	local e
	calls_off
	for e in $I/events/amdgpu/*/ $I/events/i915/*/; do
		[ -d "$e" ] && ev_off "$(basename "$(dirname "$e")")/$(basename "$e")"
	done
}

VLOADED=no
# modprobe also succeeds when the driver gives up on the graphics card.
valive() {
	grep -qs "$GPU" /sys/kernel/debug/dri/*/name
}

vtrace_on() {
	echo 0 > $T/tracing_on
	echo > $T/trace
	echo 1024 > $T/buffer_size_kb
	echo 262144 > $T/per_cpu/cpu0/buffer_size_kb
	echo mmiotrace > $T/current_tracer
	gpu_reader_start "$1"
	echo 1 > $T/tracing_on
	echo "R5MARK video $1" > $T/trace_marker
}

vtrace_off() {
	local i
	echo 0 > $T/tracing_on
	gpu_reader_stop
	for i in 1 2 3 4 5; do
		echo nop > $T/current_tracer 2>/dev/null && break
		sleep 1
	done
	echo 1024 > $T/per_cpu/cpu0/buffer_size_kb
	echo 1 > $T/tracing_on
	rm -f "$RAW/gpu.fifo"
	vlog "CPUs online again: $(cat /sys/devices/system/cpu/online)"
}

vload() {
	if [ "$M" = amd ]; then
		modprobe amdgpu "$@"
	else
		modprobe i915 enable_guc=2
	fi && VLOADED=yes
	[ $VLOADED = yes ] || vlog "modprobe $GPU failed"
	sleep 25
	if [ $VLOADED = yes ] && ! valive; then
		vlog "$GPU did not start: $(grep -a '\*ERROR\*\|Fatal error' "$RAW/kmsg.txt" \
			| tail -1 | cut -d';' -f2-)"
		VLOADED=no
	fi
	vevents_on
	for i in /sys/module/$GPU/parameters/{pg_mask,enable_guc}; do
		[ -r "$i" ] && vlog "$(basename "$i"): $(cat "$i")"
	done
}

if skip video; then
	echo "video: skipped"
elif lsmod | grep -q "^$GPU "; then
	echo "video: skipped, it needs a start of its own: only video"
elif [ ! -s $W/video/SHA256SUMS ] || ! command -v ffmpeg > /dev/null; then
	echo "video: skipped, no test videos or no ffmpeg (see pacman.txt)"
else
	GROUP=video
	V=$OUT/video
	mkdir -p "$V"
	mark "video"
	[ "$M" = intel ] && export ANV_DEBUG=video-decode
	(cd $W/video && sha256sum --quiet -c SHA256SUMS) \
		&& vlog "test videos: checksums right" || vlog "test videos: DAMAGED"
	cp $W/video/SHA256SUMS $W/video/made-with.txt "$V/"
	FIRST=$W/video/h264-8bit-1080p.mp4

	probes_set
	if [ "$M" = amd ]; then
		# The message to the power controller (Linux's own number; the number
		# on the wire is the register write to C2PMSG_66) and its parameter.
		probe 'p:r5/smu_send amdgpu:smu_msg_v1_send_msg msg=+0(%si):u32 arg=+4(%si):x32 count=+20(%si):s32'
		probe 'r:r5/smu_done amdgpu:smu_msg_v1_send_msg ret=$retval:s32'
		# struct psp_gfx_cmd_resp: the command at 8. For the load of a
		# firmware then its address at 28, its size at 36 and its type at 40.
		probe 'p:r5/psp_send amdgpu:psp_cmd_submit_buf cmd=+8(%dx):x32 address=+28(%dx):x64 size=+36(%dx):u32 type=+40(%dx):u32'
		probe 'r:r5/psp_done amdgpu:psp_cmd_submit_buf ret=$retval:s32'
		for i in start stop reset; do
			probe "p:r5/vcn_$i amdgpu:vcn_v2_0_$i"
			probe "r:r5/vcn_${i}_done amdgpu:vcn_v2_0_$i ret=\$retval:s32"
		done
	else
		probe 'p:r5/huc_load i915:intel_huc_fw_upload'
		probe 'p:r5/guc_load i915:intel_guc_fw_upload'
		probe 'p:r5/huc_auth i915:intel_huc_auth'
		probe 'r:r5/huc_auth_done i915:intel_huc_auth ret=$retval:s32'
	fi
	vevents_on
	modprobe drm
	echo 0x6 > /sys/module/drm/parameters/debug

	# 1. Every register, from the load of the driver to the engine off again,
	# and around a sleep.
	if ! vpart trace; then
		vload
	elif ! grep -qw mmiotrace $T/available_tracers; then
		vlog "trace: no mmiotrace in this kernel"
		vload
	else
		vtrace_on 1-load
		vload
		vstate 1-load
		if [ $VLOADED = yes ]; then
			gpu_part 2-first
			mkdir -p "$V/2-first"
			vcompare 2-first "$FIRST"
			vdump 2-first
			echo "R5MARK video 2-first idle" > $T/trace_marker
			# Linux turns the engine off after one second without work.
			sleep 8
			vstate 2-first
			if vpart suspend; then
				gpu_part 3-sleep
				sleep_messages
				calls_on
				gpu_sleep s2idle
				calls_off
				vevents_on
				gpu_part 4-after-sleep
				mkdir -p "$V/4-after-sleep"
				vcompare 4-after-sleep "$FIRST"
				sleep 8
				vstate 4-after-sleep
			fi
		fi
		vtrace_off
		used_tracer="${used_tracer:+$used_tracer and }video"
	fi
	echo 0 > /sys/module/drm/parameters/debug
	save "video trace"

	# 2. What the driver offers, and every video compared with the processor.
	if [ $VLOADED = yes ] && vpart files; then
		mark "video files"
		mkdir -p "$V/files"
		timeout 60 vulkaninfo > "$V/files/vulkaninfo.txt" 2>&1
		timeout 60 vulkaninfo --show-video-props > "$V/files/vulkaninfo-video.txt" 2>&1
		for i in /dev/dri/renderD*; do
			timeout 30 vainfo --display drm --device "$i"
		done > "$V/files/vainfo.txt" 2>&1
		ffmpeg -version > "$V/files/ffmpeg-version.txt" 2>&1
		for f in $W/video/*.mp4 $W/video/*.webm; do
			vcompare files "$f"
			dump_trace "$V/files/$(basename "$f").events.txt"
			save "video files, $(basename "$f")"
		done
		mark "video speed"
		for f in $W/video/*2160p.mp4 $W/video/*2160p.webm; do
			n=$(basename "$f")
			mkdir -p "$V/speed"
			# As fast as it goes, then at the speed of the video.
			vmeasure "$n.gpu-fast" vdecode 60 "$V/speed/$n.gpu-fast.txt" "$f" \
				-benchmark -f null - || vlog "speed $n: graphics card, fast: failed"
			vmeasure "$n.gpu-play" timeout -k 5 60 ffmpeg -nostdin -v verbose \
				-init_hw_device vulkan=vk -hwaccel vulkan -hwaccel_device vk \
				-hwaccel_output_format vulkan -re -stream_loop 2 -i "$f" -an \
				-benchmark -f null - > "$V/speed/$n.gpu-play.txt" 2>&1 \
				|| vlog "speed $n: graphics card, played: failed"
			vmeasure "$n.cpu-fast" timeout -k 5 60 ffmpeg -nostdin -v verbose \
				-i "$f" -an -benchmark -f null - > "$V/speed/$n.cpu-fast.txt" 2>&1 \
				|| vlog "speed $n: processor, fast: failed"
			vmeasure "$n.cpu-play" timeout -k 5 60 ffmpeg -nostdin -v verbose \
				-re -stream_loop 2 -i "$f" -an -benchmark -f null - \
				> "$V/speed/$n.cpu-play.txt" 2>&1 \
				|| vlog "speed $n: processor, played: failed"
			vlog "speed $n: $(for k in gpu-fast cpu-fast; do
				echo "$k $(grep -a '^bench: utime' "$V/speed/$n.$k.txt" | tail -1)"
			done | tr '\n' ' ')"
		done
		dump_trace "$V/speed/events.txt"
		save "video speed"
	fi

	# 3. The commands: what the driver is asked, and what the engine gets.
	if [ $VLOADED = yes ] && vpart streams; then
		mark "video streams"
		mkdir -p "$V/streams"
		for f in $W/video/*1080p.mp4 $W/video/*1080p.webm; do
			n=$(basename "$f")
			timeout -k 5 120 strace -f -tt -v -X verbose -e trace=openat,ioctl,mmap,munmap \
				-o "$V/streams/$n.strace.txt" ffmpeg -nostdin -v verbose \
				-init_hw_device vulkan=vk -hwaccel vulkan -hwaccel_device vk \
				-hwaccel_output_format vulkan -i "$f" -an -frames:v 10 -f null - \
				> "$V/streams/$n.strace.log" 2>&1 || vlog "streams $n: strace failed"
			RADV_DEBUG=dumpibs INTEL_DEBUG=bat vdecode 120 \
				"$V/streams/$n.commands.txt" "$f" -frames:v 10 -f null - \
				|| vlog "streams $n: command dump failed"
			vlog "streams $n: $(wc -c < "$V/streams/$n.commands.txt") bytes of commands"
			dump_trace "$V/streams/$n.events.txt"
			save "video streams, $n"
		done
		vdump streams
		vstate streams
		save "video streams"
	fi

	# 4. A sleep while a video plays. Last: when the computer does not come
	# back, everything else is on the stick.
	if [ $VLOADED = yes ] && vpart playsleep; then
		mkdir -p "$V/playsleep"
		sleep_messages
		calls_on
		dump_trace "$V/playsleep/events-before.txt"
		save "video, before the sleep while playing"
		mark "video playsleep"
		timeout -k 5 90 ffmpeg -nostdin -v verbose -init_hw_device vulkan=vk \
			-hwaccel vulkan -hwaccel_device vk -hwaccel_output_format vulkan \
			-re -stream_loop 9 -i "$FIRST" -an -f null - \
			> "$V/playsleep/play.txt" 2>&1 &
		PLAY=$!
		sleep 5
		echo s2idle > /sys/power/mem_sleep
		rtcwake -m mem -s 20 > "$V/playsleep/result.txt" 2>&1
		mark "video playsleep resumed"
		echo "$DEFAULT_SLEEP" > /sys/power/mem_sleep
		wait $PLAY
		vlog "playsleep: the video that was playing ended with $?"
		calls_off
		vcompare playsleep "$FIRST"
		vstate playsleep
		snap "$V/playsleep/after"
		dump_trace "$V/playsleep/events.txt"
	fi

	# 5. AMD: the start of the engine by registers alone. The driver has to go
	# first, and the text on the screen with it.
	if [ "$M" = amd ] && [ $VLOADED = yes ] && vpart direct; then
		vevents_off
		save "video, before direct"
		mark "video direct"
		echo ">>> The last part. The screen can stay dark for two minutes."
		for i in /sys/class/vtconsole/vtcon*; do
			grep -qs 'frame buffer' "$i/name" && echo 0 > "$i/bind"
		done
		modprobe -r amdgpu
		if lsmod | grep -q '^amdgpu '; then
			vlog "direct: the driver could not be taken out"
		else
			grep -qw mmiotrace $T/available_tracers && vtrace_on 5-direct
			VLOADED=no
			vload pg_mask=0xffff3fff
			mkdir -p "$V/5-direct"
			if [ $VLOADED = yes ]; then
				vcompare 5-direct "$FIRST"
				sleep 8
				vstate 5-direct
			else
				vlog "direct: the engine did not start this way"
			fi
			[ -e "$RAW/gpu.fifo" ] && vtrace_off
			for i in /sys/class/vtconsole/vtcon*; do
				grep -qs 'frame buffer' "$i/name" && echo 1 > "$i/bind"
			done
		fi
	fi
	vevents_off
	unset ANV_DEBUG
	grep -a 'amdgpu\|i915\|drm' "$RAW/kmsg.txt" | grep -avi "$AMP" > "$V/kmsg-driver.txt"
	save video
	echo
	echo "== the video step in short"
	cat "$V/parts.txt"
fi

# --- 3. brightness and volume keys, ACPI video, intel_hid (group 6) ---------

if skip keys; then
	echo "keys: skipped"
else
	mark "keys"
	d=$OUT/keys
	mkdir -p "$d"
	snap "$d/before"
	cp "$OUT/inventory/backlight.txt" "$d/backlight-before.txt"
	dyndbg "file drivers/acpi/ec.c +p"
	dyndbg "file drivers/acpi/acpi_video.c +p"
	dyndbg "file drivers/acpi/video_detect.c +p"
	dyndbg "file drivers/acpi/bus.c +p"
	dyndbg "file drivers/acpi/button.c +p"
	dyndbg "module intel_hid +p"
	dyndbg "module thinkpad_acpi +p"
	dyndbg "module hp_wmi +p"
	dyndbg "module wmi +p"
	ask "Keys test, 25 seconds. When it starts press, one at a time: brightness up twice, brightness down twice, volume up, volume down, mute, microphone mute (if there is one). No other keys."
	mark "keys session"
	$TOOLS record --mode keys --seconds 25 --out "$d/session"
	mark "keys session done"
	for b in /sys/class/backlight/*; do
		echo "$(basename "$b") brightness=$(cat "$b/brightness") actual=$(cat "$b/actual_brightness")"
	done > "$d/backlight-after.txt" 2>&1
	snap "$d/after"
	dyndbg "file drivers/acpi/acpi_video.c -p"
	dyndbg "file drivers/acpi/bus.c -p"
	dyndbg "module wmi -p"
	save keys
fi

# --- 4. audio (group 8, the Intel laptop) ----------------------------------

d=$OUT/audio
if skip audio; then
	echo "audio: skipped (noaudio)"
elif [ $M != intel ]; then
	echo "audio: skipped; group 8 is captured on the Intel laptop only"
elif grep -qE 'hid=(CSC3551|CSC3556|CLSA0100|CLSA0101)' "$OUT/inventory/acpi-devices.txt"; then
	# A Cirrus CS35L41 amplifier: R5 writes that driver clean-room
	# (docs/HARDWARE-BRINGUP.md, "Limits"). Nothing of it is captured.
	echo "audio: skipped, a CS35L41 amplifier is present (clean room)"
else
	mark "audio"
	mkdir -p "$d"
	catf /proc/asound/card*/codec#* > "$d/codec-before.txt"
	for h in /sys/class/sound/hwC*D*; do
		catf "$h/vendor_id" "$h/subsystem_id" "$h/revision_id" "$h/chip_name" \
			"$h/modelname" "$h/init_pin_configs" "$h/driver_pin_configs" \
			"$h/user_pin_configs" "$h/hints"
	done > "$d/hwdep-before.txt"
	# The legacy HDA driver is the path R5's hda driver takes; SOF is not.
	# Modules cannot simply be unloaded (thinkpad_acpi and soundwire_intel
	# hold them, X1 run of 14 Dec 2026): unbind the controller from its
	# driver, then bind snd_hda_intel with its DSP check off.
	HDA=""
	for p in /sys/bus/pci/devices/*; do
		case $(cat "$p/class") in 0x040300|0x040380|0x040100) HDA=$(basename "$p") ;; esac
	done
	# snd_intel_dspcfg decides SOF or legacy once, when it loads; SOF's
	# modules keep it loaded, so a modprobe option later is ignored (X1 run
	# of 14 Dec 2026: "no soundcards"). The choice belongs on the kernel line.
	DSPCFG=$(cat /sys/module/snd_intel_dspcfg/parameters/dsp_driver 2>/dev/null)
	if [ "$M" = intel ] && [ -n "$DSPCFG" ] && [ "$DSPCFG" != 1 ]; then
		echo "STOP audio: snd_intel_dspcfg.dsp_driver is $DSPCFG, not 1." \
			| tee "$d/controller.txt"
		echo "Restart, add snd_intel_dspcfg.dsp_driver=1 at the boot menu, then run: bash /mnt/laptop.sh only audio"
		AUDIO_STOP=1
	fi
	drv=$(basename "$(readlink "/sys/bus/pci/devices/$HDA/driver" 2>/dev/null)" 2>/dev/null)
	echo "HDA controller ${HDA:-none}, driver ${drv:-none}" | tee "$d/controller.txt"
	if [ -z "$AUDIO_STOP" ]; then
	[ -n "$drv" ] && echo "$HDA" > "/sys/bus/pci/drivers/$drv/unbind"
	sleep 2
	lsmod | grep -E '^(snd|soundwire)' > "$d/modules-left.txt"
	# The trace events exist once their modules are loaded; the codec is
	# probed only when snd_hda_intel binds, after the events are on.
	modprobe snd_hda_core
	modprobe snd_hda_codec
	ev_on hda
	ev_on hda_controller
	mark "audio probe"
	if lsmod | grep -q '^snd_hda_intel '; then
		echo 1 > /sys/module/snd_hda_intel/parameters/power_save 2>/dev/null
		echo "$HDA" > /sys/bus/pci/drivers/snd_hda_intel/bind
	else
		modprobe snd_hda_intel dsp_driver=0 power_save=1
		[ -e "/sys/bus/pci/devices/$HDA/driver" ] \
			|| echo "$HDA" > /sys/bus/pci/drivers/snd_hda_intel/bind
	fi
	echo "bound to: $(basename "$(readlink "/sys/bus/pci/devices/$HDA/driver")")" \
		| tee -a "$d/controller.txt"
	sleep 10
	mark "audio probe done"
	catf /proc/asound/cards /proc/asound/card*/codec#* > "$d/codec.txt"
	for h in /sys/class/sound/hwC*D*; do
		catf "$h/vendor_id" "$h/subsystem_id" "$h/revision_id" "$h/chip_name" \
			"$h/modelname" "$h/init_pin_configs" "$h/driver_pin_configs" \
			"$h/user_pin_configs" "$h/hints" "$h/power_on_acct" "$h/power_off_acct"
	done > "$d/hwdep.txt"
	# The legacy card is the one named HDA-Intel, whatever its number.
	C=$(awk '/HDA-Intel/ {print $1; exit}' /proc/asound/cards)
	if [ -z "$C" ]; then
		echo "STOP audio: no HDA-Intel card after the probe (see kmsg.txt)." \
			| tee -a "$d/controller.txt"
		AUDIO_STOP=1
	fi
	fi
	if [ -z "$AUDIO_STOP" ]; then
	echo "card $C" >> "$d/controller.txt"
	amixer -c "$C" scontents > "$d/amixer-before.txt" 2>&1
	amixer -c "$C" -q sset Master 40% unmute 2>/dev/null
	amixer -c "$C" -q sset Speaker 100% unmute 2>/dev/null
	mark "audio playback 1"
	timeout 8 speaker-test -D "plughw:$C,0" -c 2 -t sine -f 440 -l 1 > "$d/speaker-test-1.txt" 2>&1
	mark "audio playback 1 stop"
	sleep 14
	mark "audio idle (power save)"
	timeout 4 speaker-test -D "plughw:$C,0" -c 2 -t sine -f 660 -l 1 > "$d/speaker-test-2.txt" 2>&1
	mark "audio playback 2 stop"
	sleep 3
	amixer -c "$C" scontents > "$d/amixer-after.txt" 2>&1
	alsa-info.sh --stdout --no-upload > "$d/alsa-info.txt" 2>&1 \
		|| alsa-info --stdout --no-upload > "$d/alsa-info.txt" 2>&1
	fi
	dump_trace "$d/trace.txt"
	# The hda events stay on through the sleep step: the codec at resume.
	save audio
fi

# --- 5. Bluetooth LE, two links (group 10) ----------------------------------

d=$OUT/bt
BT1=""
BT2=""
BTMON=""
bt_start() {
	if ! command -v btmon > /dev/null || ! command -v bluetoothctl > /dev/null; then
		echo "bt: no bluez-utils"
		return 1
	fi
	flush_input
	echo
	echo ">>> Bluetooth LE test: have two Bluetooth LE devices ready (mouse, keyboard)."
	read -r -p ">>> Press Enter to start, or type s and Enter to skip: " a
	[ "$a" = s ] && return 1
	mark "bt"
	mkdir -p "$d"
	systemctl start bluetooth.service
	modprobe -r btusb 2>/dev/null
	sleep 2
	btmon -w "$RAW/bt.snoop" > /dev/null 2>&1 &
	BTMON=$!
	sleep 1
	mark "bt controller probe"
	modprobe btusb
	sleep 8
	timeout 10 bluetoothctl power on
	timeout 10 bluetoothctl show > "$RAW/bt-show.txt" 2>&1
	ask "Put both devices in pairing mode now."
	mark "bt scan"
	timeout 40 bluetoothctl --timeout 25 scan le > /dev/null 2>&1
	timeout 10 bluetoothctl devices > "$RAW/bt-devices.txt" 2>&1
	# Names on the screen only, not in the log.
	grep '^Device' "$RAW/bt-devices.txt" | nl -w2 -s'  ' > /dev/tty
	flush_input
	read -r -p ">>> Number of the first device: " a
	read -r -p ">>> Number of the second device: " b
	case "$a$b" in
		''|*[!0-9]*) echo "bt: not two numbers, skipped"; return 1 ;;
	esac
	BT1=$(grep '^Device' "$RAW/bt-devices.txt" | sed -n "${a}p" | awk '{print $2}')
	BT2=$(grep '^Device' "$RAW/bt-devices.txt" | sed -n "${b}p" | awk '{print $2}')
	local i x
	i=1
	for x in $BT1 $BT2; do
		mark "bt pair $i"
		# NoInputNoOutput: Just Works for every device, nothing to type.
		{
			echo "agent NoInputNoOutput"
			echo "default-agent"
			echo "pair $x"
			sleep 25
			echo "trust $x"
			echo "connect $x"
			sleep 10
		} | timeout 60 bluetoothctl > "$RAW/bt-pair-$i.txt" 2>&1
		timeout 10 bluetoothctl info "$x" > "$RAW/bt-info-$i.txt" 2>&1
		grep -E 'Paired|Connected' "$RAW/bt-info-$i.txt"
		i=$((i + 1))
	done
	ask "Both devices connected. After Enter: use both at the same time for 20 seconds (move the mouse, press a few letters, no words)."
	mark "bt load"
	sleep 20
	mark "bt load done"
	flush_input
	return 0
}

bt_stop() {
	[ -n "$BTMON" ] || return 0
	ask "Bluetooth after sleep: after Enter, use both devices again for 15 seconds."
	mark "bt after sleep"
	local s
	for s in $(seq 1 15); do
		echo "$s $(timeout 3 bluetoothctl devices Connected | wc -l)"
		sleep 1
	done > "$d/connected-after-sleep.txt"
	mark "bt after sleep done"
	flush_input
	local i=1 x
	for x in $BT1 $BT2; do
		timeout 10 bluetoothctl info "$x" >> "$RAW/bt-info-$i.txt" 2>&1
		i=$((i + 1))
	done
	sleep 1
	kill -INT "$BTMON" 2>/dev/null
	sleep 2
	# Not a terminal: without --columns btmon cuts names to 80 columns.
	btmon --columns 250 -r "$RAW/bt.snoop" > "$RAW/btmon.txt" 2>&1
	for f in bt-show bt-devices bt-pair-1 bt-pair-2 bt-info-1 bt-info-2 btmon; do
		[ -f "$RAW/$f.txt" ] && cp "$RAW/$f.txt" "$d/$f.txt"
	done
	for x in $BT1 $BT2; do
		timeout 10 bluetoothctl remove "$x" > /dev/null 2>&1
	done
	BTMON=""
}

if skip bt; then
	echo "bt: skipped (nobt)"
elif bt_start; then
	cp "$RAW/bt-show.txt" "$d/bt-show.txt"
	save bt
fi

# --- 6. sleep, wake and power (group 5) ------------------------------------

# The charger is out: no supply but the battery is online.
charger_out() {
	local p
	for p in /sys/class/power_supply/*; do
		[ "$(cat "$p/type" 2>/dev/null)" = Battery ] && continue
		[ "$(cat "$p/online" 2>/dev/null)" = 1 ] && return 1
	done
	return 0
}

# prep <name>: the state before a sleep, on the stick. A computer that does
# not come back leaves this. Before the countdown of a step that has one, so
# that the sleep follows the countdown at once.
prep() {
	local c=$OUT/sleep/$1
	mkdir -p "$c"
	mark "sleep $1 next"
	snap "$c/before"
	dump_trace "$c/events-before.txt"
	save "before $1"
}

cycle() {
	local name=$1 mode=$2 secs=$3 c=$OUT/sleep/$1
	[ -d "$c/before" ] || prep "$name"
	[ "$mode" != default ] && echo "$mode" > /sys/power/mem_sleep
	echo "mem_sleep for $name: $(cat /sys/power/mem_sleep)" > "$c/result.txt"
	mark "sleep $name start"
	local t0
	t0=$(date +%s)
	rtcwake -m mem -s "$secs" >> "$c/result.txt" 2>&1
	echo "rtcwake exit $?; asleep and back in $(( $(date +%s) - t0 )) s" >> "$c/result.txt"
	mark "sleep $name resumed"
	echo "pm_wakeup_irq: $(cat /sys/power/pm_wakeup_irq 2>&1)" >> "$c/result.txt"
	sleep 8
	snap "$c/after"
	echo "$DEFAULT_SLEEP" > /sys/power/mem_sleep
	dump_trace "$c/events.txt"
}

# Fresh start. The sleeps have to show what Linux does on a computer that
# nothing was done to. mmiotrace leaves damage when it stops (kernel 7.3.6): a
# mapping that did not start on a page is never taken off its list, and at the
# end it puts the old page table entry back, over whatever has that address by
# then. On 25 Dec 2026 the counters of amd_pmc read other memory after that,
# and the third sleep did not come back. The fold step also loads the sensor
# hub's driver again, and then every sleep took 10 seconds longer.
if [ -n "${used_tracer:-}" ] && { ! skip sleep || ! skip long; }; then
	again="only"
	skip sleep || again="$again sleep"
	skip long || again="$again long"
	echo
	echo ">>> The sleeps need a fresh start, because of: $used_tracer."
	echo ">>> At the end type: reboot. Then in the start menu add to the line only"
	echo ">>>   copytoram log_buf_len=16M"
	echo ">>> (without modprobe.blacklist), and type:"
	echo ">>>   mount -L R5TRACE /mnt && bash /mnt/laptop.sh $again"
	if skip xhci; then SKIP=" only nothing "; else SKIP=" only xhci "; fi
fi

if skip sleep; then
	echo "sleep: skipped (nosleep)"
else
	mark "sleep"
	if ! lsmod | grep -q "^$GPU "; then
		modprobe $GPU
		sleep 10
	fi
	sleep_messages
	dyndbg "module xhci_hcd +p"
	dyndbg "module xhci_pci +p"
	calls_on
	ev_on xhci-hcd
	for e in xhci_handle_transfer xhci_queue_trb xhci_inc_enq xhci_inc_deq \
			xhci_urb_enqueue xhci_urb_giveback xhci_urb_dequeue \
			xhci_dbc_handle_event xhci_dbc_handle_transfer; do
		ev_off xhci-hcd/$e
	done
	filter=${filter:-}
	[ -n "$filter" ] && for e in i2c_write i2c_read i2c_reply i2c_result; do
		ev_on i2c/$e "$filter"
	done
	wifi=$(basename "$(dirname "$(ls -d /sys/class/net/*/wireless 2>/dev/null | head -1)")" 2>/dev/null)
	# iwd removes the network interface and stopping it does not bring one
	# back (14 Dec 2026): only phyN is left. Make one without iwd.
	phy=$(ls /sys/class/ieee80211 2>/dev/null | head -1)
	if [ -z "$wifi" ] || [ "$wifi" = . ]; then
		wifi=""
		if [ -n "$phy" ] && iw phy "$phy" interface add r5wlan type managed; then
			wifi=r5wlan
		fi
	fi
	echo "Wi-Fi: phy ${phy:-none}, interface ${wifi:-none}" >> "$OUT/sleep/wifi.txt"
	wifi_check() {
		[ -n "$wifi" ] || return 0
		ip link set "$wifi" up 2>/dev/null
		sleep 2
		echo "$1: $wifi driver $(basename "$(readlink /sys/class/net/$wifi/device/driver)")," \
			"networks seen: $(timeout 20 iw dev "$wifi" scan 2>/dev/null | grep -c '^BSS')" \
			>> "$OUT/sleep/wifi.txt"
		ip link set "$wifi" down 2>/dev/null
	}
	wifi_check "before sleep"

	# With a person: c to f. By the clock, without one: a, b, g and h.
	# c. Woken by opening the lid.
	if ls /proc/acpi/button/lid/*/state > /dev/null 2>&1; then
		prep 3-lid
		ask "Lid test. When it starts: close the lid, count slowly to 20, then open it."
		if $TOOLS wait-lid --state closed --timeout 90; then
			sleep 2
			cycle 3-lid default 120
		else
			echo "lid not closed within 90 s" > "$OUT/sleep/3-lid-skipped.txt"
		fi
		save sleep-3
	fi

	# d. Woken by the power button.
	prep 4-power-button
	ask "Power button test. When it starts the laptop goes to sleep. When the screen is dark, press the power button ONCE, SHORT (not long)."
	sleep 3
	cycle 4-power-button default 90
	save sleep-4

	# e. Woken by a key. Not where Linux turns that off: amd_pmc does so on
	# Renoir, Cezanne and Barcelo, whose firmware can send a key press that
	# nobody made (amd_pmc_wa_irq1()). Its message is there after one sleep.
	if grep -aq 'Disabling IRQ1 wakeup source' "$RAW/kmsg.txt"; then
		echo "the kernel does not let the keyboard wake this computer" \
			| tee "$OUT/sleep/5-keyboard-skipped.txt"
	else
		prep 5-keyboard
		ask "Keyboard test. When it starts the laptop goes to sleep. When the screen is dark, count to 5 and press the space bar once. If nothing happens, wait: it wakes by itself within 60 seconds."
		sleep 3
		cycle 5-keyboard default 60
		flush_input
		save sleep-5
	fi

	# e2. Woken by the touchpad. Linux may leave that off, so it is turned on
	# for this one sleep. A touch screen with the same driver is turned on too;
	# pm_wakeup_irq says which of them woke it.
	pads=$(grep -l . /sys/bus/i2c/drivers/i2c_hid*/*/power/wakeup 2>/dev/null)
	if [ -n "$pads" ]; then
		grep -H . $pads > "$OUT/sleep/touchpad-wakeup.txt"
		for p in $pads; do echo enabled > "$p"; done
		grep -H . $pads >> "$OUT/sleep/touchpad-wakeup.txt"
		prep 5b-touchpad
		ask "Touchpad test. When it starts the laptop goes to sleep. When the screen is dark, count to 5, then stroke and click the touchpad. If nothing happens, wait: it wakes by itself within 60 seconds."
		sleep 3
		cycle 5b-touchpad default 60
		while read -r p; do
			echo "${p##*:}" > "${p%:*}"
		done < <(head -n "$(echo "$pads" | wc -l)" "$OUT/sleep/touchpad-wakeup.txt")
		flush_input
		save sleep-5b
	else
		echo "no I2C touchpad that can wake the computer" \
			> "$OUT/sleep/5b-touchpad-skipped.txt"
	fi

	# f. The charger: the firmware wakes the processor for it, and the
	# computer has to go on sleeping.
	prep 6-charger
	ask "Charger test. Connect the charger now. When it starts the laptop goes to sleep. When the screen is dark: take the charger out, count to 5, put it back. Then do nothing: it wakes by itself within 60 seconds."
	sleep 3
	cycle 6-charger default 60
	save sleep-6

	if ! skip long; then
		echo
		echo ">>> Take the charger out and leave it out."
		printf '\a' > /dev/tty
		countdown 60 "to take it out. It goes on by itself." charger_out
	fi
	[ -n "$BTMON" ] || {
		echo
		echo ">>> That was all you have to do. The rest runs by itself: about $(skip long \
			&& echo 3 || echo 14) minutes. Leave the laptop open and do not touch it."
	}

	# a. Suspend to idle, woken by the clock, with a disk open on USB.
	prep 1-s2idle-rtc
	mount -o ro -L R5TRACE /mnt
	exec 7< /mnt/laptop.sh
	sum0=$(sha256sum /mnt/laptop.sh | cut -c1-16)
	cycle 1-s2idle-rtc s2idle 20
	echo 3 > /proc/sys/vm/drop_caches
	sum1=$(sha256sum /mnt/laptop.sh 2>&1 | cut -c1-16)
	echo "usb disk open through sleep: before $sum0 after $sum1" \
		>> "$OUT/sleep/1-s2idle-rtc/result.txt"
	exec 7<&-
	umount /mnt
	wifi_check "after s2idle"
	save sleep-1

	# b. S3 (deep), if the firmware offers it.
	if grep -qw deep /sys/power/mem_sleep; then
		cycle 2-deep-rtc deep 20
		wifi_check "after deep"
		save sleep-2
	else
		echo "no deep (S3) in /sys/power/mem_sleep" > "$OUT/sleep/no-deep.txt"
	fi

	# g. A sleep that does not reach the deepest state, to see how the
	# counters and the blocker lists say so.
	for c in /sys/devices/system/cpu/cpu*/cpuidle; do
		last=$(ls -d "$c"/state* | sort -V | tail -1)
		echo 1 > "$last/disable"
	done
	echo Y > /sys/module/intel_pmc_core/parameters/warn_on_s0ix_failures 2>/dev/null
	cycle 7-not-deepest s2idle 20
	echo N > /sys/module/intel_pmc_core/parameters/warn_on_s0ix_failures 2>/dev/null
	for c in /sys/devices/system/cpu/cpu*/cpuidle/state*/disable; do
		echo 0 > "$c"
	done
	# h. Intel before Tiger Lake: the PMC keeps, for one sleep, which parts
	# were still on.
	if [ -e /sys/kernel/debug/pmc_core/slp_s0_dbg_latch ]; then
		echo Y > /sys/kernel/debug/pmc_core/slp_s0_dbg_latch
		cycle 8-latch s2idle 20
		echo N > /sys/kernel/debug/pmc_core/slp_s0_dbg_latch
	fi
	save sleep-7
fi
bt_stop
calls_off
for e in hda hda_controller xhci-hcd; do
	ev_off $e
done
for e in i2c_write i2c_read i2c_reply i2c_result; do ev_off i2c/$e; done
dyndbg "file drivers/acpi/ec.c -p"
dyndbg "module xhci_hcd -p"
save after-sleep

# --- 6b. ten minutes on the battery -----------------------------------------
# What Linux uses asleep, to compare the battery test of R5 with. Without the
# event trace: that keeps nothing awake, but there is nothing new to see.

if skip long; then
	echo "long: skipped"
else
	flush_input
	if ! charger_out; then
		echo
		echo ">>> Battery test, 10 minutes. Take the charger out and leave the laptop"
		echo ">>> alone; it wakes by itself."
		printf '\a' > /dev/tty
		countdown 60 "to take it out. Without that this test is left out." charger_out
	fi
	mkdir -p "$OUT/sleep"
	if ! charger_out; then
		echo "long: left out, the charger is connected" | tee "$OUT/sleep/no-battery-test.txt"
	else
		cycle 9-battery default 600
		save long
	fi
fi

# --- 7. mmiotrace of the USB controller with the stick, across a sleep ------
# Last, because it unbinds the controller the stick is on: only with
# copytoram. mmiotrace takes the other CPUs offline while it runs.

d=$OUT/xhci
if skip xhci; then
	echo "xhci: skipped (noxhci)"
elif [ $COPYTORAM != yes ]; then
	echo "xhci: skipped (boot with copytoram for this step)"
elif ! grep -qw mmiotrace $T/available_tracers; then
	echo "xhci: skipped (no mmiotrace in this kernel)"
else
	dev=$(readlink -f /dev/disk/by-label/R5TRACE)
	PCI=$(readlink -f "/sys/class/block/$(basename "$dev")" \
		| grep -o '[0-9a-f]\{4\}:[0-9a-f]\{2\}:[0-9a-f]\{2\}\.[0-9]' | tail -1)
	echo "the stick is on $PCI"
	mkdir -p "$d"
	lspci -nnvvv -s "$PCI" > "$d/lspci.txt" 2>&1
	mark "xhci trace"
	echo "$PCI" > /sys/bus/pci/drivers/xhci_hcd/unbind
	sleep 2
	echo 0 > $T/tracing_on
	echo > $T/trace
	echo 32768 > $T/buffer_size_kb
	echo mmiotrace > $T/current_tracer
	cat $T/trace_pipe > "$RAW/xhci-mmiotrace.txt" &
	PIPE=$!
	echo 1 > $T/tracing_on
	echo "R5MARK probe" > $T/trace_marker
	echo "$PCI" > /sys/bus/pci/drivers/xhci_hcd/bind
	sleep 12
	echo "R5MARK suspend" > $T/trace_marker
	rtcwake -m mem -s 20 > "$d/rtcwake.txt" 2>&1
	echo "R5MARK resumed" > $T/trace_marker
	sleep 12
	echo "R5MARK end" > $T/trace_marker
	echo 0 > $T/tracing_on
	sleep 2
	# The tracer cannot change while trace_pipe is still open (EBUSY).
	kill $PIPE 2>/dev/null
	wait $PIPE 2>/dev/null
	for i in 1 2 3 4 5; do
		echo nop > $T/current_tracer 2>/dev/null && break
		sleep 1
	done
	mark "xhci trace done"
	echo "trace lines: $(wc -l < "$RAW/xhci-mmiotrace.txt")"
	mv "$RAW/xhci-mmiotrace.txt" "$d/mmiotrace.txt"
	lsusb -t > "$d/lsusb-tree-after.txt" 2>&1
	found=no
	for i in $(seq 1 30); do
		[ -e /dev/disk/by-label/R5TRACE ] && { found=yes; break; }
		sleep 1
	done
	if [ $found = no ]; then
		echo "the stick did not come back by itself" > "$d/stick.txt"
		ask "Pull the stick out, put it back in the same port, wait 5 seconds."
	else
		echo "the stick came back by itself" > "$d/stick.txt"
	fi
fi

kill $KMSG $INHIBIT 2>/dev/null
sleep 1
save end
echo
printf '\a' > /dev/tty
echo "Done. Type: poweroff"
