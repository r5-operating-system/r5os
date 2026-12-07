#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# The firmware boot entry and BootNext (docs/EFI-RUNTIME.md, "Boot variables
# from userland"; docs/design/INSTALLER.md step 3). Run as root by a launch
# job of scripts/qemu-stability-tests.py (STAB_ROOT, with STAB_OVMF), with
# efi_boot_test planted in /boot/home/stabtests. Two starts:
#
#   1. list the variables; the refused writes; add the entry on every EFI
#      system partition found; add again (same number, same order); set
#      BootNext; restart.
#   2. BootCurrent must be the entry, BootNext gone, every old entry still
#      in BootOrder.
#
# Every line for the host starts with "stab:"; the last one is "stab: done".
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
T=/boot/home/stabtests/efi_boot_test
STATE=/boot/home/efiboot.state
list() {
	"$T" list > /tmp/efiboot-list.txt 2>&1
	while IFS= read -r line; do say "$1 $line"; done < /tmp/efiboot-list.txt
}
order() {
	"$T" list 2>/dev/null | sed -n 's/^BootOrder: //p'
}

if [ -f "$STATE" ]; then
	. "$STATE"
	say "efi phase 2 (after restart), expecting Boot$NUMBER"
	list after-restart
	current=$("$T" list | sed -n 's/^BootCurrent: //p')
	next=$("$T" list | sed -n 's/^BootNext: //p')
	if [ "$current" = "$NUMBER" ]; then
		say "PASS BootNext started Boot$NUMBER"
	else
		say "FAIL BootCurrent is $current, not $NUMBER"
	fi
	case "$next" in
		[0-9A-F][0-9A-F][0-9A-F][0-9A-F]) say "FAIL BootNext still set: $next" ;;
		*) say "PASS BootNext is gone ($next)" ;;
	esac
	now=$(order)
	missing=""
	for entry in $(echo "$BEFORE" | tr ',' ' '); do
		echo ",$now," | grep -q ",$entry," || missing="$missing $entry"
	done
	if [ -z "$missing" ]; then
		say "PASS every old entry still in BootOrder ($now)"
	else
		say "FAIL missing from BootOrder:$missing ($now)"
	fi
	rm -f "$STATE"
	say done
	exit 0
fi

say "efi phase 1, root uid $(id -u)"
if [ ! -e /dev/misc/efi_vars ]; then
	say "FAIL /dev/misc/efi_vars missing (no UEFI start, or the module did not load)"
	grep "efi" /var/log/syslog | tail -5 | while IFS= read -r line; do
		say "syslog $line"
	done
	say done
	exit 1
fi
list before
BEFORE=$(order)

"$T" refused > /tmp/efiboot-refused.txt 2>&1
code=$?
while IFS= read -r line; do say "$line"; done < /tmp/efiboot-refused.txt
[ "$code" -eq 0 ] && say "PASS all refused" || say "FAIL a write was not refused"
[ "$(order)" = "$BEFORE" ] && say "PASS BootOrder unchanged by the refused writes" \
	|| say "FAIL BootOrder changed: $(order)"

# sudo_server may still be starting.
i=0
while [ "$i" -lt 60 ] && ! /bin/ps | grep -q sudo_server; do
	sleep 1
	i=$((i + 1))
done

NUMBER=""
for part in $("$T" esp); do
	out=$("$T" add "$part" 2>&1)
	say "add $part: $out"
	case "$out" in
		"number "*) [ -z "$NUMBER" ] && NUMBER=${out#number } ;;
	esac
done
if [ -z "$NUMBER" ]; then
	say "FAIL no entry added"
	list after
	say done
	exit 1
fi
first=$(order | cut -d, -f1)
[ "$first" = "$NUMBER" ] && say "PASS Boot$NUMBER is first" \
	|| say "FAIL first in BootOrder is $first"

ORDER1=$(order)
part=$("$T" esp | head -1)
again=$("$T" add "$part" 2>&1)
say "add again $part: $again"
[ "$(order)" = "$ORDER1" ] && say "PASS adding again changes nothing" \
	|| say "FAIL BootOrder changed on the second add: $(order)"

missing=""
for entry in $(echo "$BEFORE" | tr ',' ' '); do
	echo ",$ORDER1," | grep -q ",$entry," || missing="$missing $entry"
done
[ -z "$missing" ] && say "PASS every old entry kept" \
	|| say "FAIL old entries dropped:$missing"

list after
say "next: $("$T" next "$NUMBER" 2>&1)"
list with-next
echo "NUMBER=$NUMBER" > "$STATE"
echo "BEFORE=$BEFORE" >> "$STATE"
# Let the session part (efi-boot-guest.sh) run before the restart.
i=0
while [ ! -f /boot/home/efiboot.session ] && [ "$i" -lt 300 ]; do
	sleep 1
	i=$((i + 1))
done
rm -f /boot/home/efiboot.session
say "shot before-restart"
sync
sleep 5
say "restarting for BootNext"
shutdown -r
