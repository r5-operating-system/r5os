#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of the parts of a sleep that need no hardware: the order of the
# steps and the way back, the calls with a limit, a processor that answers late,
# the clock, the gate in front of a disk, what the programs hear, which
# drivers of the device tree can sleep, the way to the PCI configuration, what
# usb_disk decides after a wake, what HD Audio sends its codecs again, the
# firmware's memory and the power resources of the wake devices, what the
# firmware hears of S0ix and in which order, the power controller and the
# counters of S0ix, the NVMe
# controller code with a controller that is played, the clock of the sound
# cards, the mixer after a stop, the commands of HD Audio at a reset, and when
# the computer goes to sleep by itself, which devices get their lowest power
# state in S0ix, what they get back of their configuration, and in which order
# an NVMe disk goes to sleep (docs/POWER.md, section 6). What it does
# not run is in
# scripts/sleep-host/sleep_order_test.cpp. Takes about fifteen seconds.
#
# HAIKU=<folder>: the Haiku tree, for the unchanged files of the NVMe driver,
# when it is not in haiku/ of this checkout.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
# On a Windows drive <string.h> would find the stand-in for <String.h>.
mkdir "$out/include"
cp "$root"/scripts/sleep-host/include/*.h "$out/include"
cp "$root/distro/kernel/headers/private/kernel/r5_sleep_order.h" \
	"$root/distro/kernel/headers/private/kernel/r5_sleep_worker.h" \
	"$root/distro/kernel/headers/private/kernel/r5_sleep_mark.h" \
	"$root/distro/kernel/headers/private/kernel/r5_sleep_drivers.h" \
	"$root/distro/kernel/headers/private/kernel/r5_sleep_gate.h" \
	"$root/distro/kernel/headers/private/kernel/r5_sleep_idle.h" \
	"$root/distro/kernel/headers/private/kernel/r5_amd_pmc.h" \
	"$root/distro/kernel/headers/private/kernel/r5_sleep_tables.h" \
	"$root/distro/kernel/headers/private/kernel/r5_rtc.h" \
	"$root/distro/kernel/headers/private/kernel/boot/r5_acpi_nvs.h" \
	"$root/distro/kernel/src/add-ons/kernel/bus_managers/acpi/r5_wake_power.h" \
	"$root/distro/kernel/headers/private/system/r5_sleep_request.h" \
	"$root/distro/kernel/src/add-ons/kernel/busses/pci/x86/r5_pci_window.h" \
	"$root/distro/media/src/add-ons/kernel/drivers/audio/hda/hda_codec_defs.h" \
	"$root/distro/media/src/add-ons/kernel/drivers/audio/hda/r5_hda_settings.h" \
	"$root/distro/media/src/add-ons/kernel/drivers/audio/hda/r5_hda_commands.h" \
	"$root/distro/power/lib/PowerTell.h" \
	"$root/distro/power/server/power_sleep.h" \
	"$root/distro/power/server/power_sleep.cpp" \
	"$root/distro/power/server/sleep_decision.h" \
	"$root/distro/desktop/src/apps/deskbar/SleepReason.h" \
	"$root/distro/kernel/headers/private/kernel/r5_usb.h" \
	"$root/distro/kernel/src/add-ons/kernel/drivers/disk/usb/usb_disk/usb_disk_wake.h" \
	"$root/distro/kernel/headers/private/kernel/r5_sleep_power.h" \
	"$root/distro/kernel/headers/private/kernel/r5_pci_extended.h" \
	"$root/distro/kernel/src/add-ons/kernel/drivers/disk/nvme/r5_nvme_sleep.h" \
	"$root/distro/kernel/src/add-ons/kernel/bus_managers/acpi/r5_device_power.h" \
	"$out/include"

nvme=src/add-ons/kernel/drivers/disk/nvme
haiku=${HAIKU:-$root/haiku}
if [ ! -f "$haiku/$nvme/libnvme/nvme_pci.h" ]; then
	echo "no NVMe driver in $haiku; name the Haiku tree: HAIKU=<folder> $0" >&2
	exit 1
fi
cp "$haiku/src/add-ons/kernel/drivers/audio/hda/hda_controller_defs.h" \
	"$out/include"
mkdir "$out/nvme"
cp -r "$haiku/$nvme/libnvme" "$out/nvme/libnvme"
cp "$root/distro/kernel/$nvme"/libnvme/* "$out/nvme/libnvme"
cp "$haiku/$nvme/compat/nvme_log.h" "$root"/scripts/sleep-host/nvme/* \
	"$out/nvme"
mv "$out/nvme/nvme_pci.h" "$out/nvme/libnvme"
	# (found there first)

# The drivers that sleep through the device manager may not program their
# function through the old PCI module: the PCI bus manager then takes them for
# an old-style driver without a sleep hook, and the computer stays awake.
# xhci.cpp gets that module, too, but only reads.
add_ons=src/add-ons/kernel
for folder in drivers/disk/nvme busses/scsi/ahci busses/virtio busses/usb \
		drivers/disk/virtual/virtio_block drivers/network/ether/virtio; do
	if grep -rnE 'PCIModule->|B_PCI_MODULE_NAME' \
			"$root/distro/kernel/$add_ons/$folder" | grep -v '/xhci.cpp:' \
		|| grep -rnE '[^fd]pci->(write_pci_config|configure_msix?)' \
			"$root/distro/kernel/$add_ons/busses/usb/xhci.cpp"; then
		echo "FAIL $folder programs its device through the old PCI module" >&2
		exit 1
	fi
	echo "PASS $folder leaves the old PCI module alone"
done

multi_audio=distro/media/src/add-ons/media/media-add-ons/multi_audio
mixer=distro/media/src/add-ons/media/media-add-ons/mixer
for sanitizer in address,undefined thread; do
	g++ -std=c++17 -Wall -Wextra -Wno-unused-parameter -g -pthread \
		-fsanitize=$sanitizer -I"$out/include" -o "$out/test" \
		"$root/scripts/sleep-host/sleep_order_test.cpp" \
		"$out/include/power_sleep.cpp"
	echo "-- $sanitizer"
	"$out/test"
	g++ -std=c++17 -Wall -Wextra -g -fsanitize=$sanitizer -I"$out/include" \
		-o "$out/s0ix_test" "$root/scripts/sleep-host/s0ix_test.cpp"
	"$out/s0ix_test"
	flags="-std=gnu11 -Wall -Wno-unused -Wno-unknown-pragmas -g \
		-fsanitize=$sanitizer -I$out/nvme -I$out/nvme/libnvme"
	gcc $flags -Dmalloc=host_malloc -Dcalloc=host_calloc \
		-c -o "$out/nvme_ctrlr.o" "$out/nvme/libnvme/nvme_ctrlr.c"
	gcc $flags -o "$out/nvme_test" "$out/nvme/nvme_wake_test.c" \
		"$out/nvme_ctrlr.o"
	"$out/nvme_test"
	g++ -std=c++17 -Wall -Wextra -g -fsanitize=$sanitizer -I"$out/include" \
		-I"$root/$multi_audio" -o "$out/time_test" \
		"$root/scripts/sleep-host/time_computer_test.cpp" \
		"$root/$multi_audio/TimeComputer.cpp"
	"$out/time_test"
	g++ -std=c++17 -Wall -Wextra -g -fsanitize=$sanitizer -I"$out/include" \
		-I"$root/$mixer" -o "$out/mixer_test" \
		"$root/scripts/sleep-host/mixer_clock_test.cpp"
	"$out/mixer_test"
	g++ -std=c++17 -Wall -Wextra -g -fsanitize=$sanitizer -I"$out/include" \
		-o "$out/hda_test" "$root/scripts/sleep-host/hda_commands_test.cpp"
	"$out/hda_test"
	g++ -std=c++17 -Wall -Wextra -g -pthread -fsanitize=$sanitizer \
		-I"$out/include" -o "$out/power_test" "$root/scripts/sleep-host/sleep_power_test.cpp"
	"$out/power_test"
done
