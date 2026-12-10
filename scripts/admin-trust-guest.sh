#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The runtime checks of #5051 (installer audit, December 2026), session
# side, run as the signed-in person (not uid 0) on Try R5. Run:
#
#   scripts/make-windows-fat-disk.sh DISK
#   scripts/build-stability-tests.sh BIN
#   TRTEST_GUEST=scripts/admin-trust-guest.sh \
#   TRTEST_ROOT=scripts/admin-trust-root.sh \
#   TRTEST_EXTRA=BIN/admin_trust_test TRTEST_DISKS=DISK \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# M1: a program with a Yes from the administrator prompt may not write the
#     firmware's start menu (the host presses Enter for Yes).
# M2: the registrar and a service's signature; r5_admin_send() to a team
#     that is not uid 0.
# M4 in DriveSetup: Mount all mounts the Windows disk's FAT volumes
#     read-only on the medium.
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
shot() { sleep 3; say "shot $1"; sleep 3; }
note() { echo "$*" >> "$out/notes.txt"; }
say start
n=0
while [ $n -lt 40 ] && ! hey application/x-vnd.Be-TSKB get Frame of Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 10
T=/tmp/admin_trust_test
cp /boot/home/users/user/admin_trust_test "$T" && chmod 755 "$T"
note "id: $(id)"
cat /tmp/admin-trust/root.txt >> "$out/notes.txt" 2>&1

note "== M2: the running sudo_server's signature"
"$T" register application/x-vnd.R5OS-sudo_server 3 >> "$out/notes.txt" 2>&1
note "== M2: r5_admin_send() to a team that is not uid 0"
"$T" register application/x-vnd.R5OS-trust-fake 20 > "$out/fake.txt" 2>&1 &
sleep 5
"$T" send application/x-vnd.R5OS-trust-fake >> "$out/notes.txt" 2>&1
sleep 17
cat "$out/fake.txt" >> "$out/notes.txt"

note "== M1: firmware calls after a Yes"
# The root part writes this team's grant, as Login does after a Yes: a test
# program from an unknown publisher gets No as the default button, and the
# prompt takes no scripted click.
"$T" yes-efi /tmp/admin-trust/efi-team > "$out/m1.txt" 2>&1
shot m1-after
cat "$out/m1.txt" >> "$out/notes.txt"

note "== M4: DriveSetup, Mount all"
note "mounted before: $(df | grep -c virtio_block)"
/boot/system/apps/DriveSetup > /dev/null 2>&1 &
sleep 10
shot drivesetup
# DriveSetup asks the administrator prompt when it starts; Yes is the
# default button for R5's own programs.
say "key ret"
sleep 8
shot drivesetup-yes
say "keys alt shift m"
sleep 10
shot drivesetup-mount-all
df >> "$out/notes.txt" 2>&1
for mp in $(df | grep virtio_block | awk '{print $1}'); do
	if touch "$mp/user-write-test" 2> /dev/null; then
		note "the session could write to $mp"
		rm -f "$mp/user-write-test"
	else
		note "the session could not write to $mp: $(touch "$mp/user-write-test" 2>&1)"
	fi
done
note "== root part"
cat /tmp/admin-trust/root.txt >> "$out/notes.txt" 2>&1
sync; sleep 5
say done
