#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# GitHub #5539, the root half: run by qemu-stability-tests.py as STAB_ROOT
# (a launch job, uid 0). Writes "stab:" lines to the serial port.
#
# 1. reuse: a folder whose ".." is cached, then removed, then a new folder
#    in the block of its inode. Before the fix the new folder gets the
#    removed folder's cached "..", and getcwd() in it fails or names another
#    folder. Two ways to leave the stale "..", five rounds each:
#    remove   sit in the folder, remove it, look at ".." (bfs_lookup() in a
#             removed folder cached it again)
#    rename   look at "..", then move an empty folder over it with mv -T
#             (bfs_rename() over an empty folder left it)
#    Needs no package and no session. This hits the race on purpose; the
#    package rounds below only hit it by chance. Each way is counted on its
#    own: PASS needs at least one reused folder that passed in that way,
#    and the overall "reuse PASS" needs both ways to pass. A round whose
#    inode was not reused is NOT TESTED, never PASS.
#    The entry cache must be large enough that the stale ".." is still in
#    it when the reused folder is checked: with 1 GB of free memory or more
#    it holds 16 x 8192 entries (EntryCache::Init()), with less 8 x 1024.
#    qemu-stability-tests.py starts QEMU with 4096 MB; a round adds at most
#    about 6000 entries. On main a run without "reuse FAIL" means "not
#    reproduced", not "no bug": look at the "folder" numbers.
# 2. packages: once the signed-in account's checker (getcwd-5539-guest.sh)
#    is running in /tmp, a small package is installed and uninstalled
#    $ROUNDS times with pkgman. The checker reports.
#
# The folder /tmp/r5-5539 is shared with the checker (mode 1777):
#   ready    the checker is running        (written by the checker)
#   pkgstart the package rounds begin      (written here; the checker's
#            time limit for the package rounds starts here)
#   pkgdone  the package rounds are over   (written here)
#   pkgok    every round installed and uninstalled the package (written
#            here, before pkgdone); without it the checker's result says
#            nothing about package changes

ROUNDS=10
SHARE=/tmp/r5-5539

say() { echo "stab: 5539 $*" > /dev/dprintf 2> /dev/null; }

inode() { ls -di "$1" 2>/dev/null | awk '{print $1}'; }

mkdir -p "$SHARE" && chmod 1777 "$SHARE"
rm -f "$SHARE/ready" "$SHARE/pkgstart" "$SHARE/pkgdone" "$SHARE/pkgok"

# --- 1. reuse -------------------------------------------------------------
reuse_round() { # <round> <remove|rename>
	local base="/tmp/r5-5539-reuse-$2-$1" old reused="" i real expect
	rm -rf "$base"
	# BFS puts a new folder's inode 8 allocation groups after its parent's.
	# c is made right after a, so it lands in a's group, and folders made in
	# c land in the group of b, where b's freed block is.
	mkdir "$base" && mkdir "$base/a" && mkdir "$base/c" \
		&& mkdir "$base/a/b" || { say "reuse $2 $1: FAIL mkdir"; return 1; }
	old="$(inode "$base/a/b")"
	say "reuse $2 $1: inodes a $(inode "$base/a") b $old c $(inode "$base/c")"
	if [ "$2" = remove ]; then
		# Sit in b, remove it, then look at "..": a lookup in a removed
		# folder.
		(
			cd "$base/a/b" || exit 1
			rmdir "$base/a/b" || exit 2
			ls -a .. > /dev/null 2>&1
			/bin/pwd -P > /dev/null 2>&1
			exit 0
		)
	else
		# Look at b's ".." while b is there (that caches it), then move an
		# empty folder of the same parent over b: rename over a folder.
		(
			mkdir "$base/a/s" || exit 1
			ls -a "$base/a/b/.." > /dev/null 2>&1 || exit 2
			mv -T "$base/a/s" "$base/a/b" || exit 3
			[ "$(inode "$base/a/b")" != "$old" ] || exit 4
			rmdir "$base/a/b" || exit 5
			exit 0
		)
	fi
	local rc=$?
	if [ $rc -ne 0 ]; then
		say "reuse $2 $1: NOT TESTED, could not set up the stale \"..\" (step $rc)"
		count "$2" SKIP
		rm -rf "$base"
		return 0
	fi
	rmdir "$base/a"
	# The inode is freed when the last reference goes; new folders then take
	# its block.
	sleep 1
	i=0
	while [ $i -lt 3000 ]; do
		mkdir "$base/c/n$i" || break
		if [ "$(inode "$base/c/n$i")" = "$old" ]; then
			reused="$base/c/n$i"
			break
		fi
		i=$((i + 1))
	done
	if [ -z "$reused" ]; then
		say "reuse $2 $1: NOT TESTED, inode $old not reused after $i folders (last $(inode "$base/c/n$((i - 1))"))"
		count "$2" SKIP
		rm -rf "$base"
		return 0
	fi
	expect="/boot/system/cache/tmp/${reused#/tmp/}"
	real="$(cd "$reused" && /bin/pwd -P 2>&1)"
	rc=$?
	if [ $rc -ne 0 ] || [ "$real" != "$expect" ]; then
		say "reuse $2 $1: FAIL getcwd in $reused (inode $old, folder $i) exit $rc: $real"
		say "reuse $2 $1: inside: $(cd "$reused" && ls -di . .. 2>&1 | tr '\n' ' '); c is $(inode "$base/c")"
		count "$2" FAIL
	else
		say "reuse $2 $1: ok inode $old reused by folder $i, getcwd $real"
		count "$2" OK
	fi
	rm -rf "$base"
}

# count <way> <OK|FAIL|SKIP>: one counter per way and result
count() { eval "R_$1_$2=\$((R_$1_$2 + 1))"; }

say "reuse: memory $(sysinfo -mem 2>/dev/null | head -1)"
any_fail=0
all_pass=1
for way in remove rename; do
	eval "R_${way}_OK=0 R_${way}_FAIL=0 R_${way}_SKIP=0"
	for round in 1 2 3 4 5; do
		reuse_round $round $way
	done
	eval "ok=\$R_${way}_OK fail=\$R_${way}_FAIL skip=\$R_${way}_SKIP"
	if [ $fail -gt 0 ]; then
		say "reuse $way FAIL $fail of $((ok + fail)) reused folders ($skip rounds not tested)"
		any_fail=1
		all_pass=0
	elif [ $ok -gt 0 ]; then
		say "reuse $way PASS $ok reused folders ($skip rounds not tested)"
	else
		say "reuse $way NOT TESTED: no folder reused an inode in $skip rounds"
		all_pass=0
	fi
done
if [ $any_fail -ne 0 ]; then
	say "reuse FAIL"
elif [ $all_pass -ne 0 ]; then
	say "reuse PASS (remove and rename)"
else
	say "reuse NOT TESTED: not both ways had a reused folder"
fi

# --- 2. packages ----------------------------------------------------------
work=/tmp/r5-5539-package
rm -rf "$work"
mkdir -p "$work/content/apps/R5 Getcwd Test/one/two" \
	"$work/content/apps/R5 Getcwd Test/three" \
	"$work/content/data/deskbar/menu/Applications"
for f in a b c d e; do
	echo "$f" > "$work/content/apps/R5 Getcwd Test/one/two/$f"
	echo "$f" > "$work/content/apps/R5 Getcwd Test/three/$f"
done
ln -s "../../../../apps/R5 Getcwd Test/three/a" \
	"$work/content/data/deskbar/menu/Applications/R5 Getcwd Test"
cat > "$work/content/.PackageInfo" << 'EOF'
name			r5_getcwd_test
version			1-1
architecture	any
summary			"Test package for GitHub 5539"
description		"Installed and removed by getcwd-5539-root.sh."
packager		"R5 Operating System Contributors"
vendor			"R5 Operating System"
licenses		{ "MIT" }
copyrights		{ "2026 R5 Operating System Contributors" }
provides		{ r5_getcwd_test = 1-1 }
requires		{ }
EOF
package="$work/r5_getcwd_test-1-1-any.hpkg"
if ! out="$(package create -C "$work/content" "$package" 2>&1)"; then
	say "package FAIL package create: $out"
	touch "$SHARE/pkgdone"
	exit 1
fi

# wait for the checker (signed-in account), up to 10 minutes
i=0
while [ ! -f "$SHARE/ready" ] && [ $i -lt 600 ]; do
	sleep 1
	i=$((i + 1))
done
if [ ! -f "$SHARE/ready" ]; then
	say "package FAIL the checker did not start"
	touch "$SHARE/pkgdone"
	exit 1
fi

pkgman uninstall -y r5_getcwd_test > /dev/null 2>&1
touch "$SHARE/pkgstart"
worked=0
round=1
while [ $round -le $ROUNDS ]; do
	pkgman install -y "$package" > "$work/install.log" 2>&1
	rc_in=$?
	sleep 2
	pkgman uninstall -y r5_getcwd_test > "$work/uninstall.log" 2>&1
	rc_out=$?
	say "package round $round: install exit $rc_in, uninstall exit $rc_out"
	if [ $rc_in -eq 0 ] && [ $rc_out -eq 0 ]; then
		worked=$((worked + 1))
	else
		say "package round $round: install: $(tail -3 "$work/install.log" | tr '\n' ' ')"
		say "package round $round: uninstall: $(tail -3 "$work/uninstall.log" | tr '\n' ' ')"
	fi
	# the checker keeps going in the time the failure lasted before
	sleep 10
	round=$((round + 1))
done
if [ $worked -eq $ROUNDS ]; then
	touch "$SHARE/pkgok"
	say "package PASS $worked of $ROUNDS rounds installed and uninstalled"
else
	say "package FAIL only $worked of $ROUNDS rounds installed and uninstalled"
fi
touch "$SHARE/pkgdone"
