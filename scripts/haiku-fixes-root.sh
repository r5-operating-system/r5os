#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Root part of the QEMU checks for the Haiku ticket fixes, run by
# scripts/qemu-tracker-cleanup.py as TRTEST_ROOT (a launch job, as root,
# once the disks are mounted, before Sign in). It waits for the desktop
# (pkgman before it crashed package_daemon, #5393), then runs pkgman for
# #5369 and #5367, answered "no", so nothing is installed. Its results go to the serial port and to
# /tmp/haiku-fixes/notes.txt; /tmp/haiku-fixes/root-done says it is done.
# The session part, scripts/haiku-fixes-guest.sh, waits for that before it
# prints "done" and copies the notes.

# Under the harness PATH is a shell variable but not exported, so timeout
# and every other child that searches PATH found nothing (run 2: "timeout:
# failed to run command"). Exported here; commands under timeout also use
# their full path.
PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
d=/tmp/haiku-fixes
mkdir -p "$d"
chmod 1777 "$d"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$d/notes.txt"; }
result() { say "$*"; note "$*"; }
oneline() { tr '\n' ' ' | tr -s ' '; }
say "root start $(id -u)"

# Not before the desktop: pkgman this early crashed package_daemon in run 3
# (#5393) and the boot never reached Sign in. Wait up to 180 s for the
# session part's marker or a running Deskbar, then 20 s more.
n=0
while [ $n -lt 90 ] && [ ! -e /boot/home/users/user/.trtest-ready ] \
		&& ! ps 2> /dev/null | grep -q '[D]eskbar'; do
	sleep 2; n=$((n + 1))
done
sleep 20
say "root ready after $((n * 2 + 20)) s"

note "root part: $(id)"

# ---- #5369 pkgman lists the changes sorted (R5 #3722) ----------------------
echo no > $d/no.txt
pk=$d/pk
for p in zz mm aa; do
	mkdir -p $pk/$p
	cat > $pk/$p/.PackageInfo << EOF
name			trtest_$p
version			1.0-1
architecture	any
summary			"QEMU check package $p"
description		"A package for the pkgman list check."
packager		"R5 test <test@example.invalid>"
vendor			"R5 test"
licenses		{ "MIT" }
copyrights		{ "2026 R5 Operating System Contributors" }
provides		{ trtest_$p = 1.0-1 }
EOF
	timeout 60 /bin/package create -C $pk/$p $pk/trtest_$p-1.0-1-any.hpkg \
		>> "$d/notes.txt" 2>&1
done
timeout 120 /bin/pkgman install $pk/trtest_zz-1.0-1-any.hpkg \
	$pk/trtest_aa-1.0-1-any.hpkg $pk/trtest_mm-1.0-1-any.hpkg \
	< $d/no.txt > $pk/install.txt 2>&1
note "5369 pkgman install, answered no (exit $?):"
cat $pk/install.txt >> "$d/notes.txt"
grep "install package trtest_" $pk/install.txt | sed 's/^ *//' > $pk/got.txt
sort $pk/got.txt > $pk/sorted.txt
if [ "$(wc -l < $pk/got.txt)" -eq 3 ] && cmp -s $pk/got.txt $pk/sorted.txt; then
	result "5369 PASS install lines sorted: $(cut -d' ' -f3 $pk/got.txt | oneline)"
else
	result "5369 FAIL install lines: $(cut -d' ' -f3 $pk/got.txt | oneline) ($(tail -n 1 $pk/install.txt | oneline))"
fi

# ---- #5367 pkgman update names the conflict (R5 #3125) ---------------------
# The conflict needs a repository with a conflicting update: only a network
# smoke test here.
timeout 180 /bin/pkgman update bash < $d/no.txt > $pk/update.txt 2>&1
note "5367 pkgman update bash, answered no (exit $?):"
cat $pk/update.txt >> "$d/notes.txt"
result "5367 INFO network smoke test, pkgman update bash: $(tail -n 2 $pk/update.txt | oneline)"
result "5367 INFO the conflict case needs a repository with a conflicting update (by hand)"

chmod 644 "$d/notes.txt"
say "root done"
touch "$d/root-done"
