#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# STAB_ROOT of the test in which the devices lose their power in S0ix
# (docs/POWER.md, section 6). scripts/test-sleep-devices.sh starts it, with
# scripts/qemu-stability-tests.py and STAB_SLEEP=devices. Runs as root.
#
#  1. five sleeps. On the boot disk and on an NVMe, an AHCI and a USB disk, files
#     are written until the sleep stops the program that writes them; nothing
#     calls sync. After the wake every file has to be whole, also when the disk
#     was unmounted and mounted, so that it is read from the disk itself (not
#     the boot disk). The network controller has to have been in D3hot. The AHCI
#     and the USB controller of QEMU cannot go there: they have no power
#     management capability, so only real hardware shows that. The NVMe disk has
#     two ways: it rests in its deepest power state and stays in D0, or it is
#     shut down and goes to D3hot. The log says which one it took.
#  2. four sleeps that the driver r5_sleep_test stops. With "tree" and "late"
#     every other device is asleep by then, the PCI devices in D3hot. The
#     computer stays awake, says why, and the files are whole.
#  3. one more sleep after those
#
# Every line for the host starts with "stab:". A line with FAIL is a failure.
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
fail=0
bad() { say "sleep FAIL $*"; fail=1; }
TEST=/dev/misc/r5_sleep_test
BOOT=/boot/system/var/log/sleep-devices

tries=0
while ! ps | grep -q '/Deskbar$\|/Deskbar ' && [ $tries -lt 300 ]; do
	sleep 1
	tries=$((tries + 1))
done
sleep 15

# The host wrote its name on the AHCI disk.
AHCI=
for disk in $(find /dev/disk/ata /dev/disk/scsi -name raw 2> /dev/null); do
	[ "$(dd if="$disk" bs=512 count=1 2> /dev/null | head -c 12)" \
		= "R5-AHCI-DISK" ] && AHCI=$disk
done
NVME=/dev/disk/nvme/0/raw
USB=$(ls -d /dev/disk/usb/*/0/raw 2> /dev/null | sed -n 1p)
say "sleep disks: nvme $NVME ahci $AHCI usb $USB"

mount_volume() {
	mount -t bfs "$2" "/tmp/vol-$1" 2>&1
}

mkdir -p $BOOT
VOLUMES=boot
folder_of() { [ "$1" = boot ] && echo $BOOT || echo "/tmp/vol-$1"; }
disk_of() {
	case $1 in
		nvme) echo "$NVME" ;;
		ahci) echo "$AHCI" ;;
		usb) echo "$USB" ;;
	esac
}
for name in nvme ahci usb; do
	disk=$(disk_of $name)
	mkdir -p /tmp/vol-$name
	if [ -z "$disk" ] || [ ! -e "$disk" ]; then
		bad "the $name disk is missing"
	elif ! out=$(mkfs -q -t bfs "$disk" "sleep$name" 2>&1) \
			|| ! out=$(mount_volume $name "$disk"); then
		bad "no volume on the $name disk: $out"
	else
		VOLUMES="$VOLUMES $name"
	fi
done

dd if=/dev/urandom of=/tmp/pattern bs=64k count=16 2> /dev/null
SUM=$(sha256sum < /tmp/pattern)

# Writes 1 MiB files, one after the other, until /tmp/stop is there. The oldest
# go away: 20 are left.
write_files() {
	folder=$(folder_of "$1")
	n=0
	while [ ! -e /tmp/stop ]; do
		if ! dd if=/tmp/pattern of="$folder/file$n" bs=64k \
				2> /tmp/write-$1.txt; then
			bad "$1: write: $(tail -1 /tmp/write-$1.txt)"
			return
		fi
		n=$((n + 1))
		[ $n -gt 20 ] && rm -f "$folder/file$((n - 21))"
	done
	echo $n > /tmp/written-$1
}

check_files() {
	folder=$(folder_of "$1")
	count=0
	for file in "$folder"/file*; do
		[ "$(sha256sum < "$file" 2> /dev/null)" = "$SUM" ] \
			|| bad "$2, $1: $file is not what was written"
		count=$((count + 1))
	done
	# and one that was written just before the sleep, and not since
	[ "$(sha256sum < "$folder/last" 2> /dev/null)" = "$SUM" ] \
		|| bad "$2, $1: the file from just before the sleep is not whole"
	[ $count -ge 1 ] || bad "$2, $1: no files"
}

# "Busy" is tried again: Tracker looks at a volume for a moment.
remount() {
	tries=0
	while ! out=$(unmount "/tmp/vol-$1" 2>&1); do
		tries=$((tries + 1))
		if [ $tries -ge 40 ]; then
			bad "$1 was not unmounted in 20 s: $out"
			return 1
		fi
		sleep 0.5
	done
	out=$(mount_volume "$1" "$(disk_of "$1")") \
		|| { bad "$1 was not mounted again: $out"; return 1; }
}

log() { cat /boot/system/var/log/syslog.old /boot/system/var/log/syslog \
	2> /dev/null; }
count_lines() { log | grep -c "$1"; }

# The syslog has every PCI device of the start, then its class. The address is
# written as in "PCI: 0:0:31.2 in D3hot".
# $1: base class, sub class and interface, $2: the vendor, or nothing for any
address_of() {
	log | awk -v class="$1" -v vendor="$2" '
		/PCI: \[dom / {
			sub(/.*\[dom */, "")
			maker = $0
			sub(/.*vendor /, "", maker)
			split($0, n, /[^0-9]+/)
			address = n[1] ":" n[2] ":" n[4] "." n[5]
			known = vendor == "" || substr(maker, 1, 4) == vendor
		}
		/PCI:   class_base / {
			sub(/.*class_base /, "")
			gsub(/,/, "")
			if (known && $1 $3 $5 == class)
				print address
		}' | sort -u
}

RESTS="rests in power state"
count_down() { count_lines "PCI: $(cat /tmp/address-$1) in D3hot"; }

# Before a sleep in which the devices go to D3hot
note_devices() {
	for name in ahci xhci e1000e nvme; do
		count_down $name > /tmp/before-$name
	done
	count_lines "$RESTS" > /tmp/before-rests
}

# After it. $1: what that sleep was
check_devices() {
	[ "$(count_down e1000e)" -gt "$(cat /tmp/before-e1000e)" ] \
		|| bad "$1: e1000e ($(cat /tmp/address-e1000e)) was not in D3hot"
	for name in ahci xhci; do
		[ "$(count_down $name)" = "$(cat /tmp/before-$name)" ] \
			|| say "sleep $1: $name was in D3hot, let the test require it"
	done
	if [ "$(count_down nvme)" -gt "$(cat /tmp/before-nvme)" ]; then
		say "sleep $1: the NVMe disk was shut down and in D3hot"
	elif [ "$(count_lines "$RESTS")" -gt "$(cat /tmp/before-rests)" ]; then
		say "sleep $1: the NVMe disk rested in its own power state, in D0"
	else
		bad "$1: the NVMe disk did not rest and was not in D3hot"
	fi
}

# $1: what this sleep is, $2: the reason it has to be refused for, or nothing
sleep_once() {
	rm -f /tmp/stop
	for name in $VOLUMES; do
		rm -f "$(folder_of $name)"/file*
			# or those of all sleeps together fill the disk
		write_files $name &
	done
	sleep 3
	for name in $VOLUMES; do
		cp /tmp/pattern "$(folder_of $name)/last" || bad "$1, $name: cp"
	done
	out=$(r5sleep --wake 5 2>&1)
	result=$?
	sleep 3
		# the disks are written to again
	touch /tmp/stop
	wait
	rm -f /tmp/stop
	if [ -n "$2" ]; then
		[ $result = 0 ] && bad "$1: it slept"
		case "$out" in
			*"$2"*) ;;
			*) bad "$1: wrong reason: $out" ;;
		esac
	else
		[ $result = 0 ] || bad "$1: $out"
		case "$out" in
			*", but "*) bad "$1: $out" ;;
		esac
	fi
	[ -e /boot/system/var/log/r5-sleep-mark ] && bad "$1: the mark is there"
	for name in $VOLUMES; do
		check_files $name "$1"
		if [ $name != boot ] && remount $name; then
			check_files $name "$1, read from the disk"
		fi
	done
	ping -c 3 10.0.2.2 > /tmp/ping.txt 2>&1 \
		|| bad "$1: no network: $(tail -1 /tmp/ping.txt)"
	say "sleep $1: $out"
}

# The other network card is a virtio one, of the same class.
address_of 010601 > /tmp/address-ahci
address_of 0c0330 > /tmp/address-xhci
address_of 020000 8086 > /tmp/address-e1000e
address_of 010802 > /tmp/address-nvme
for name in ahci xhci e1000e nvme; do
	say "sleep controller $name: $(cat /tmp/address-$name)"
	[ "$(grep -c . /tmp/address-$name)" = 1 ] \
		|| bad "not one $name controller: $(cat /tmp/address-$name)"
done

# A driver that is loaded while the computer goes to sleep keeps it awake.
ls -R /dev > /dev/null 2>&1
sleep 5

round=1
while [ $round -le 5 ]; do
	before=$(count_lines "PCI: .* in D3hot")
	note_devices
	sleep_once "round $round"
	down=$(($(count_lines "PCI: .* in D3hot") - before))
	say "sleep round $round: $down devices were in D3hot"
	check_devices "round $round"
	round=$((round + 1))
done
[ $fail = 0 ] && say "sleep devices rounds ok"

fail=0
ls /dev/misc > /dev/null	# finds the driver
if [ -e $TEST ]; then
	for mode in refuse hook tree late; do
		case $mode in
			refuse) reason="the test driver refuses" ;;
			hook) reason="the test hook did not go to sleep" ;;
			*) reason="r5_sleep_test/tree_v1 did not go to sleep" ;;
		esac
		echo $mode > $TEST || bad "$mode: the test driver does not take it"
		before=$(count_lines "PCI: .* in D3hot")
		note_devices
		sleep_once "stopped by $mode" "$reason"
		echo off > $TEST
		down=$(($(count_lines "PCI: .* in D3hot") - before))
		say "sleep stopped by $mode: $down devices were in D3hot"
		case $mode in
			tree|late) check_devices "stopped by $mode" ;;
		esac
	done
	sleep 5
		# the late one falls asleep after its limit, and is woken again
	sleep_once "after the stopped ones"
else
	bad "the driver r5_sleep_test is not there"
fi

# what the PCI bus manager has to say, for whoever reads the log
log | grep "PCI: .*\(D3hot\|lost its settings\|after the sleep\|signals a wake\
\)" | sed 's/.*PCI: /PCI: /' | sort | uniq -c > /tmp/pci.txt
while IFS= read -r line; do say "sleep $line"; done < /tmp/pci.txt
grep -q "did not come back\|did not take\|does not turn on\|and stays so" \
	/tmp/pci.txt && bad "a device did not get its configuration back"
for name in $VOLUMES; do
	[ $name = boot ] || unmount /tmp/vol-$name
done
rm -rf $BOOT
[ $fail = 0 ] && say "sleep devices stopped ok"
say "done"
