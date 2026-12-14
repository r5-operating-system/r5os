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
# with "copytoram log_buf_len=16M" on the kernel line, then:
#   mount -L R5TRACE /mnt && bash /mnt/laptop.sh
# Optional words: notouch, nokeys, noaudio, nobt, nosleep, noxhci skip that
# step; "only audio sleep" runs only the steps named (and the inventory).
#
# Everything is written to /tmp first. Before every save to the stick,
# mask-capture.py masks MAC and Bluetooth addresses, network names, device
# names, serial numbers and Bluetooth key material; raw files that hold
# them (the btmon capture) stay in /tmp/r5lap/raw and never reach the stick.
# The script saves after each step, so a hang in a later step loses nothing.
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

dump_trace() {
	cat $I/trace > "$1"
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

ask() {
	flush_input
	echo
	echo ">>> $*"
	read -r -p ">>> Press Enter when ready. " _
}

# Mask, then copy to the stick.
save() {
	echo "== saving ($1)"
	cp "$RAW/run.txt" "$OUT/run.txt"
	cp "$RAW/kmsg.txt" "$OUT/kmsg.txt"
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
	cp -r "$OUT"/. "/mnt/$DEST/"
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
	catf /sys/kernel/debug/amd_pmc/s0ix_stats \
		/sys/kernel/debug/amd_pmc/smu_fw_info \
		/sys/kernel/debug/amd_pmc/amd_pmc_idlemask > "$d/pmc.txt"
	for f in slp_s0_residency_usec package_cstate_show substate_residencies \
			substate_requirements substate_status_registers \
			substate_live_status_registers lpm_latch_mode ltr_show \
			pch_ip_power_gating_status; do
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

# --- 0. packages and quiet services ----------------------------------------

echo "== packages"
if ls /mnt/pkgs-laptop/*.pkg.tar.zst > /dev/null 2>&1; then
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
save inventory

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
	ask "Touch test, 25 seconds. After Enter: one finger moving, two fingers, two-finger scroll, a click, then your palm flat on the pad. Touch screen: one and two fingers. TrackPoint: push it."
	mark "touch session"
	$TOOLS record --mode touch --seconds 25 --out "$d/session"
	mark "touch session done"
	dump_trace "$d/session-trace.txt"
	echo 0 > /sys/module/i8042/parameters/debug 2>/dev/null
	for e in i2c_write i2c_read i2c_reply i2c_result; do ev_off i2c/$e; done
	for e in smbus_write smbus_read smbus_reply smbus_result; do ev_off smbus/$e; done
	save touch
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
	ask "Keys test, 25 seconds. After Enter press, one at a time: brightness up twice, brightness down twice, volume up, volume down, mute, microphone mute (if there is one). No other keys."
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

DEFAULT_SLEEP=$(sed 's/.*\[\(.*\)\].*/\1/' /sys/power/mem_sleep)
cycle() {
	local name=$1 mode=$2 secs=$3 c=$OUT/sleep/$1
	mkdir -p "$c"
	snap "$c/before"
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

if skip sleep; then
	echo "sleep: skipped (nosleep)"
else
	mark "sleep"
	echo 1 > /sys/power/pm_print_times
	echo 1 > /sys/power/pm_debug_messages
	dyndbg "file drivers/acpi/x86/s2idle.c +p"
	dyndbg "file drivers/acpi/sleep.c +p"
	dyndbg "file drivers/acpi/ec.c +p"
	dyndbg "module amd_pmc +p"
	dyndbg "module intel_pmc_core +p"
	dyndbg "module xhci_hcd +p"
	dyndbg "module xhci_pci +p"
	ev_on power/suspend_resume
	ev_on power/device_pm_callback_start
	ev_on power/device_pm_callback_end
	ev_on xhci-hcd
	for e in xhci_handle_transfer xhci_queue_trb xhci_inc_enq xhci_inc_deq \
			xhci_urb_enqueue xhci_urb_giveback xhci_urb_dequeue \
			xhci_dbc_handle_event xhci_dbc_handle_transfer; do
		ev_off xhci-hcd/$e
	done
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

	# a. Suspend to idle, woken by the clock, with a disk open on USB.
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

	# c. Woken by opening the lid.
	if ls /proc/acpi/button/lid/*/state > /dev/null 2>&1; then
		ask "Lid test. After Enter: close the lid, count slowly to 20, then open it."
		if $TOOLS wait-lid --state closed --timeout 90; then
			sleep 2
			cycle 3-lid default 120
		else
			echo "lid not closed within 90 s" > "$OUT/sleep/3-lid-skipped.txt"
		fi
		save sleep-3
	fi

	# d. Woken by the power button.
	ask "Power button test. After Enter the laptop goes to sleep. When the screen is dark, press the power button ONCE, SHORT (not long)."
	sleep 3
	cycle 4-power-button default 90
	save sleep-4
fi
bt_stop
for e in hda hda_controller power/suspend_resume power/device_pm_callback_start \
		power/device_pm_callback_end xhci-hcd; do
	ev_off $e
done
for e in i2c_write i2c_read i2c_reply i2c_result; do ev_off i2c/$e; done
dyndbg "file drivers/acpi/ec.c -p"
dyndbg "module xhci_hcd -p"
save after-sleep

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
echo "Done. Type: poweroff"
