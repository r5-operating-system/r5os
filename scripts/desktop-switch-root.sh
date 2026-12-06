#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# STAB_ROOT script for qemu-stability-tests.py (see
# scripts/desktop-switch-guest.sh). Runs as root from a launch job: waits for
# the Sign in, then runs desktop_switch_stress, which signs a second account
# in and out and switches between the two and Sign in, with window_stress and
# app_quit_stress on the desktops, and reports what app_server left behind.
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
CYCLES="${CYCLES:-32}"
waited=0
while [ ! -e /boot/home/stab-uid ] && [ "$waited" -lt 900 ]; do
	sleep 5
	waited=$((waited + 5))
done
if [ ! -e /boot/home/stab-uid ]; then
	say "switch: FAIL nobody signed in"
	exit 1
fi
first=$(cat /boot/home/stab-uid)
# the programs run as other uids; /boot/home is private
mkdir -p /tmp/switchtests
cp /boot/home/stabtests/window_stress /boot/home/stabtests/app_quit_stress \
	/boot/home/stabtests/desktop_switch_stress /tmp/switchtests/
chmod 755 /tmp/switchtests /tmp/switchtests/*
sleep 20
say "app_server before: $(ps | grep app_server | grep -v grep | head -1)"
/tmp/switchtests/desktop_switch_stress "$first" "$CYCLES" 2002 \
	/tmp/switchtests > /tmp/switch.txt 2>&1
say "switch: exit $?"
say "app_server after: $(ps | grep app_server | grep -v grep | head -1)"
say "syslog reference count: $(grep -c 'reference count' /var/log/syslog)"
say "syslog debugger: $(grep -c 'entered the debugger\|DEBUGGER' \
	/var/log/syslog)"
say "syslog outside the compose slot: $(grep -c \
	'outside the compose slot' /var/log/syslog)"
say "syslog compose late: $(grep -c 'compose late' /var/log/syslog)"
say "syslog gpu off: $(grep -c 'gpu compositor off\|gpu draw off' \
	/var/log/syslog)"
ls /boot/system/cache/debug 2>/dev/null | head -5 | while IFS= read -r line; do
	say "debug-report $line"
done
sync
touch /boot/home/stab-switch-done
