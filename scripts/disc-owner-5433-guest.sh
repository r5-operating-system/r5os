#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# A CD in a drive belongs to the person on screen (#5433), in QEMU, as the
# signed-in "user". The test disc is the Rock Ridge image of
# scripts/make-iso-test.sh (volume R5ISOTEST, every file uid 0, a
# setuid-root program and script), in an IDE CD-ROM through TRTEST_CDROM.
#
# A disc that is already in the drive at start is not mounted: like Haiku,
# the mount_server's first scan mounts only the volumes that were mounted
# last time, removable media included. So the guest first notes what it
# sees, then has the harness take the disc out and put it back
# ("trtest: eject", "trtest: insert"), as a person does. The mount_server
# mounts an inserted disc for the person on screen. The harness does not
# log out or switch users, so the hand-over from one person to another (and
# from root, at Sign in, for a disc mounted last time) is not checked; any
# hand-over line in the syslog is noted.
#
#   wsl bash scripts/make-iso-test.sh /home/nickr/r5os/iso-test-5433
#   TRTEST_GUEST=scripts/disc-owner-5433-guest.sh \
#   TRTEST_CDROM=/home/nickr/r5os/iso-test-5433/iso-test.iso \
#   scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# The result is the line "trtest: 5433 PASS" or "trtest: 5433 FAIL"; every
# check, and what the guest saw of the drive, is in trtest-out/notes.txt.

PR=5433
home=/boot/home/users/user
out=$home/trtest-out
mp=/R5ISOTEST
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
shot() { sleep 3; say "shot $1"; sleep 3; }
note() { echo "$*" >> "$out/notes.txt"; }
oneline() { tr '\n' ';'; }
failed=0
check() {
	# check NAME GOT WANT
	# Each result is also a trtest line at once, on the serial log, in case
	# QEMU stops before notes.txt reaches the disk.
	if [ "$2" = "$3" ]; then
		note "ok   $1: $2"
		say "check ok $1: $2"
	else
		note "FAIL $1: got '$2', want '$3'"
		say "check FAIL $1: got '$2', want '$3'"
		failed=1
	fi
}
mounted() { df 2> /dev/null | grep -c R5ISOTEST; }
owner() { stat -c '%u' $mp 2> /dev/null; }
# What the guest sees of the drive: the device nodes, the partitions with
# their file system, and what the syslog says about the CD, iso9660 and the
# mount_server.
diagnose() {
	note "--- $1"
	note "/dev/disk: $(find /dev/disk -name raw 2>&1 | oneline)"
	note "mountvolume -l: $(mountvolume -l 2>&1 | oneline)"
	note "df: $(df 2> /dev/null | grep R5ISOTEST)"
	note "syslog: $(grep -a -i -E 'atapi|cd-?rom|scsi_cd|iso9660|R5ISOTEST|mount_server' \
		/var/log/syslog 2> /dev/null | tail -25 | oneline)"
}

say start
n=0
while [ $n -lt 40 ] && ! hey application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 10
me=$(id -u)
my_gid=$(id -g)
note "start $(date), id: $(id)"

# ---- the disc that was in the drive at start --------------------------------
diagnose "at start"
# QEMU has more than one ATAPI device; the one that counts holds the disc.
check "drive with the disc" "$(mountvolume -l 2>&1 | grep R5ISOTEST \
	| grep -c -i -E '\((atapi|scsi)/')" 1
check "disc seen as R5ISOTEST" "$(mountvolume -l 2>&1 | grep -c R5ISOTEST)" 1
note "mounted at start: $(mounted) (0 expected: not mounted last time)"

# ---- take it out and put it back ---------------------------------------------
say eject
k=0
while [ $k -lt 20 ] && [ "$(mountvolume -l 2>&1 | grep -c R5ISOTEST)" != 0 ]; do
	sleep 1; k=$((k + 1))
done
note "disc gone after ${k} s: $(mountvolume -l 2>&1 | grep -c R5ISOTEST)"
sleep 3
say insert
k=0
while [ $k -lt 60 ] && [ "$(owner)" != "$me" ]; do
	sleep 1; k=$((k + 1))
done
diagnose "after insert (${k} s)"
note "listing: $(ls -lnR $mp 2>&1 | oneline)"
check "mounted" "$(mounted)" 1
shot disc-owner

# ---- the person shown owns every file --------------------------------------
others=$(find $mp ! -user "$me" 2>&1 | wc -l | tr -d ' ')
check "files not owned by user" "$others" 0
check "root owner" "$(stat -c '%u %g' $mp 2> /dev/null)" "$me $my_gid"
check "readme owner" "$(stat -c '%u %g' $mp/readme.txt 2> /dev/null)" \
	"$me $my_gid"
check "rootshell owner" "$(stat -c '%u' $mp/rootshell 2> /dev/null)" "$me"

# ---- no setuid or setgid bit -----------------------------------------------
check "files with setuid or setgid" \
	"$(find $mp \( -perm -4000 -o -perm -2000 \) 2>&1 | wc -l | tr -d ' ')" 0
check "rootshell mode" "$(stat -c '%a' $mp/rootshell 2> /dev/null)" 500
check "rootscript mode" "$(stat -c '%a' $mp/rootscript.sh 2> /dev/null)" 500
shell=$($mp/rootshell 2>&1)
note "rootshell: $shell"
check "rootshell euid" \
	"$(echo "$shell" | sed -n 's/.*euid=\([0-9]*\).*/\1/p')" "$me"

# ---- nothing for the group or others ---------------------------------------
check "files open to group or others" \
	"$(find $mp -perm /077 2>&1 | wc -l | tr -d ' ')" 0
check "root mode" "$(stat -c '%a' $mp 2> /dev/null)" 500
check "readme mode" "$(stat -c '%a' $mp/readme.txt 2> /dev/null)" 400
check "folder mode" "$(stat -c '%a' $mp/folder 2> /dev/null)" 500
check "readme" "$(cat $mp/readme.txt 2>&1)" "hello from the iso"

note "hand-over lines: $(grep -a 'disc R5ISOTEST' /var/log/syslog \
	2> /dev/null | oneline)"
note "end $(date)"
sync
if [ "$failed" = 0 ]; then
	say "$PR PASS"
else
	say "$PR FAIL"
fi
sleep 2
say done
