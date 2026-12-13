#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# A disk image opened by a person (#4977) in QEMU, as the signed-in "user":
# "open" on the .iso (what a double-click does: mountvolume, its preferred
# program) mounts it read-only through the mount_server. Then every file
# belongs to "user", nothing has a setuid bit, the setuid-root program and
# script in the image do not run as root, a write is refused, someone else
# (uid 2001, through scripts/iso-root.sh) can neither list nor read it, and
# Tracker's Unmount unmounts it and unregisters the image. Opened once more,
# it is unmounted and unregistered when "user" logs out (through Deskbar's
# Log out); scripts/iso-root.sh checks that and prints the result.
#
# The image and the tool come from scripts/make-iso-test.sh (WSL):
#   wsl bash scripts/make-iso-test.sh /home/nickr/r5os/iso-test-4977
#   TRTEST_GUEST=scripts/iso-guest.sh TRTEST_ROOT=scripts/iso-root.sh \
#   TRTEST_EXTRA=/home/nickr/r5os/iso-test-4977/iso-test.iso:/home/nickr/r5os/iso-test-4977/iso-test-tool \
#   scripts/qemu-tracker-cleanup.py IMAGE OUT
# The result is the line "trtest: <PR> PASS" or "trtest: <PR> FAIL", from
# scripts/iso-root.sh after the log out; every check is in
# trtest-out/notes.txt.

PR=5432
T=application/x-vnd.Be-TRAK
home=/boot/home/users/user
out=$home/trtest-out
d=$home/isotest
mp=/R5ISOTEST
mkdir -p "$out" "$d"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
shot() { sleep 3; say "shot $1"; sleep 3; }
note() { echo "$*" >> "$out/notes.txt"; }
oneline() { tr '\n' ';'; }
failed=0
check() {
	# check NAME GOT WANT
	if [ "$2" = "$3" ]; then
		note "ok   $1: $2"
	else
		note "FAIL $1: got '$2', want '$3'"
		failed=1
	fi
}
mounted() { df 2> /dev/null | grep -c R5ISOTEST; }
images() { diskimage list 2> /dev/null | grep -c iso-test.iso; }

say start
n=0
while [ $n -lt 40 ] && ! hey application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
me=$(id -u)
my_gid=$(id -g)
note "start $(date), id: $(id)"

cp $home/iso-test.iso $d/iso-test.iso
chmod 644 $d/iso-test.iso
mimeset -f $d/iso-test.iso
check "type" "$(catattr -d BEOS:TYPE $d/iso-test.iso 2> /dev/null)" \
	"application/x-cd-image"
check "registered before" "$(images)" 0

# ---- open it as a double-click does ---------------------------------------
open $d/iso-test.iso
k=0
while [ $k -lt 40 ] && [ "$(mounted)" = 0 ]; do sleep 1; k=$((k + 1)); done
sleep 5
note "mounted after ${k} s; df: $(df 2> /dev/null | grep R5ISOTEST)"
check "mounted" "$(mounted)" 1
check "registered" "$(images)" 1
note "diskimage list: $(diskimage list 2>&1 | oneline)"
note "listing: $(ls -lnR $mp 2>&1 | oneline)"
note "windows: $(timeout 10 hey $T get Title of Window 0 2>&1 | oneline)"
shot iso-opened

# ---- owner, modes, read, write ---------------------------------------------
check "root owner" "$(stat -c '%u %g' $mp 2> /dev/null)" "$me $my_gid"
check "root mode" "$(stat -c '%a' $mp 2> /dev/null)" 500
check "readme owner" "$(stat -c '%u %g' $mp/readme.txt 2> /dev/null)" \
	"$me $my_gid"
check "readme mode" "$(stat -c '%a' $mp/readme.txt 2> /dev/null)" 400
check "folder mode" "$(stat -c '%a' $mp/folder 2> /dev/null)" 500
check "inner mode" "$(stat -c '%a' $mp/folder/inner.txt 2> /dev/null)" 400
check "rootshell owner" "$(stat -c '%u' $mp/rootshell 2> /dev/null)" "$me"
check "rootshell mode (no setuid)" "$(stat -c '%a' $mp/rootshell 2> /dev/null)" \
	500
check "rootscript mode (no setuid)" \
	"$(stat -c '%a' $mp/rootscript.sh 2> /dev/null)" 500
check "readme" "$(cat $mp/readme.txt 2>&1)" "hello from the iso"
check "inner" "$(cat $mp/folder/inner.txt 2>&1)" "inner"
touch $mp/new.txt > /dev/null 2>&1
check "write refused" "$?" 1

# ---- the setuid-root files do not run as root ------------------------------
shell=$($mp/rootshell 2>&1)
note "rootshell: $shell"
check "rootshell euid" "$(echo "$shell" | sed -n 's/.*euid=\([0-9]*\).*/\1/p')" \
	"$me"
check "rootscript uid" "$($mp/rootscript.sh 2>&1)" "$me"

# ---- someone else (uid 2001, as root's helper) -----------------------------
rm -f /tmp/iso-res
echo "$mp" > /tmp/iso-req.tmp
chmod 644 /tmp/iso-req.tmp
mv /tmp/iso-req.tmp /tmp/iso-req
k=0
while [ $k -lt 30 ] && [ ! -f /tmp/iso-res ]; do sleep 1; k=$((k + 1)); done
other=$(cat /tmp/iso-res 2> /dev/null)
note "someone else: $(echo "$other" | oneline)"
check "other list" "$(echo "$other" | sed -n 's/^list: //p')" \
	"Permission denied"
check "other read" "$(echo "$other" | sed -n 's/^read: //p')" \
	"Permission denied"

# ---- open the same image again: the same volume ---------------------------
open $d/iso-test.iso
sleep 8
check "opened twice: one mount" "$(mounted)" 1
check "opened twice: one image" "$(images)" 1

# ---- Tracker's Unmount ----------------------------------------------------
# Its windows are closed first, as for a stick: an open folder keeps a
# volume busy.
hey $T quit Window R5ISOTEST > /dev/null 2>&1
sleep 2
dev=$(stat -c %d $mp 2> /dev/null)
note "unmount device $dev: $(hey -s $T umnt with "device_id=int32($dev)" 2>&1 \
	| oneline)"
k=0
while [ $k -lt 30 ] && [ "$(mounted)" != 0 ]; do sleep 1; k=$((k + 1)); done
sleep 3
note "after unmount (${k} s): df: $(df 2> /dev/null | grep -c R5ISOTEST), \
mount point: $(ls -ld $mp 2>&1)"
check "unmounted" "$(mounted)" 0
check "unregistered" "$(images)" 0
check "mount point gone" "$(test -e $mp && echo there || echo gone)" gone
shot iso-unmounted

# ---- log out: the image of someone who logs out goes (owner, 13 Dec 2026) --
open $d/iso-test.iso
k=0
while [ $k -lt 40 ] && [ "$(mounted)" = 0 ]; do sleep 1; k=$((k + 1)); done
sleep 5
check "open before log out" "$(mounted)" 1
check "registered before log out" "$(images)" 1
note "syslog: $(grep -a 'disk image' /var/log/syslog 2> /dev/null | tail -8 \
	| oneline)"
note "log out $(date)"
# This script ends with the session: scripts/iso-root.sh checks what is
# left after the log out and prints the result line.
echo "$failed" > /tmp/iso-failed.tmp
chmod 644 /tmp/iso-failed.tmp
mv /tmp/iso-failed.tmp /tmp/iso-failed
echo "$PR $mp" > /tmp/iso-logout.tmp
chmod 644 /tmp/iso-logout.tmp
mv /tmp/iso-logout.tmp /tmp/iso-logout
sleep 2
# Deskbar's Log out, as its alert answers "Log out" (BarApp, kConfirmLogout).
hey -s application/x-vnd.Be-TSKB CfLo with "which=int32(1)" > /dev/null 2>&1
sleep 120
