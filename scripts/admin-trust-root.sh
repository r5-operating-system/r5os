#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Root part of the #5051 checks (scripts/admin-trust-guest.sh), run by
# scripts/qemu-tracker-cleanup.py as TRTEST_ROOT before Sign in, with the
# disk of scripts/make-windows-fat-disk.sh attached as TRTEST_DISKS. It
# notes how the mount_server mounted that disk at boot and unmounts it, so
# that DriveSetup mounts it again in the session.
out=/tmp/admin-trust
mkdir -p "$out"
note() { echo "$*" >> "$out/root.txt"; }
sleep 5
note "== at boot (mount_server)"
df | grep virtio_block >> "$out/root.txt" 2>&1
for mp in $(df | grep virtio_block | awk '{print $1}'); do
	if touch "$mp/root-write-test" 2> /dev/null; then
		note "root could write to $mp"
		rm -f "$mp/root-write-test"
	else
		note "root could not write to $mp"
	fi
	unmount "$mp" && note "unmounted $mp"
done
sync

# M1: when the session's test program has written its team, give that team
# a grant the way Login does after a Yes (the grant file is Login's, uid 0,
# mode 0644), for ten minutes.
chmod 1777 "$out"
n=0
while [ $n -lt 300 ] && [ ! -s "$out/efi-team" ]; do
	sleep 2; n=$((n + 1))
done
if [ -s "$out/efi-team" ]; then
	team=$(cat "$out/efi-team")
	echo "team $team until $(( $(date +%s) + 600 ))" \
		>> /boot/system/settings/r5-machine-unlock
	note "granted team $team"
	touch "$out/efi-team.granted"
fi
