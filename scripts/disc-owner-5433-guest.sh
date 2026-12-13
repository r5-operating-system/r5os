#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# A CD in a drive belongs to the person on screen (#5433), in QEMU, as the
# signed-in "user". The test disc is the Rock Ridge image of
# scripts/make-iso-test.sh (volume R5ISOTEST, every file uid 0, a
# setuid-root program and script), attached as an IDE CD-ROM through
# TRTEST_CDROM. The mount_server mounts it before Sign in for root and
# mounts it again for "user" at Sign in; that hand-over is checked through
# its syslog line ("disc R5ISOTEST now belongs to uid N"). The harness does
# not log out or switch users, so the hand-over from one person to another
# is not checked here.
#
#   wsl bash scripts/make-iso-test.sh /home/nickr/r5os/iso-test-5433
#   TRTEST_GUEST=scripts/disc-owner-5433-guest.sh \
#   TRTEST_CDROM=/home/nickr/r5os/iso-test-5433/iso-test.iso \
#   scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# The result is the line "trtest: 5433 PASS" or "trtest: 5433 FAIL"; every
# check is in trtest-out/notes.txt.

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
	if [ "$2" = "$3" ]; then
		note "ok   $1: $2"
	else
		note "FAIL $1: got '$2', want '$3'"
		failed=1
	fi
}
mounted() { df 2> /dev/null | grep -c R5ISOTEST; }
owner() { stat -c '%u' $mp 2> /dev/null; }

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

# ---- the disc is handed to "user" at Sign in -------------------------------
# Wait until it is mounted and belongs to "user". When the mount_server did
# not mount it at start (Mount settings), mount it the way the Mount menu
# does: that request goes through the same owner check.
k=0
while [ $k -lt 40 ] && [ "$(owner)" != "$me" ]; do
	sleep 1; k=$((k + 1))
	if [ $k = 20 ] && [ "$(mounted)" = 0 ]; then
		note "not mounted at start; mountvolume: $(mountvolume R5ISOTEST 2>&1 \
			| oneline)"
	fi
done
note "after ${k} s: df: $(df 2> /dev/null | grep R5ISOTEST)"
note "listing: $(ls -lnR $mp 2>&1 | oneline)"
handover=$(grep -a 'mount_server: .*disc R5ISOTEST' /var/log/syslog \
	2> /dev/null | tail -3)
note "syslog: $(echo "$handover" | oneline)"
check "mounted" "$(mounted)" 1
check "syslog: handed to user" \
	"$(echo "$handover" | grep -c "disc R5ISOTEST now belongs to uid $me")" 1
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

note "end $(date)"
if [ "$failed" = 0 ]; then
	say "$PR PASS"
else
	say "$PR FAIL"
fi
say done
