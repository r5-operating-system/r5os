#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# GitHub #5539, the root half: run by qemu-stability-tests.py as STAB_ROOT
# (a launch job, uid 0). Writes "stab:" lines to the serial port.
#
# 1. reuse: a folder that is looked into after it was removed, then a new
#    folder in the block of its inode. Before the fix the new folder gets the
#    removed folder's cached "..", and getcwd() in it fails or names another
#    folder. Needs no package and no session.
# 2. packages: once the signed-in account's checker (getcwd-5539-guest.sh)
#    is running in /tmp, a small package is installed and uninstalled
#    $ROUNDS times with pkgman. The checker reports.
#
# The folder /tmp/r5-5539 is shared with the checker (mode 1777):
#   ready    the checker is running        (written by the checker)
#   pkgdone  the package rounds are over   (written here)

ROUNDS=10
SHARE=/tmp/r5-5539

say() { echo "stab: 5539 $*" > /dev/dprintf 2> /dev/null; }

inode() { ls -di "$1" 2>/dev/null | awk '{print $1}'; }

mkdir -p "$SHARE" && chmod 1777 "$SHARE"
rm -f "$SHARE/ready" "$SHARE/pkgdone"

# --- 1. reuse -------------------------------------------------------------
reuse_round() { # <round>
	local base="/tmp/r5-5539-reuse-$1" old reused="" i real expect
	rm -rf "$base"
	mkdir -p "$base/a/b" || { say "reuse $1: FAIL mkdir"; return 1; }
	old="$(inode "$base/a/b")"
	# Sit in b, remove it, then look at "..": a lookup in a removed folder.
	(
		cd "$base/a/b" || exit 1
		rmdir "$base/a/b" || exit 2
		ls -a .. > /dev/null 2>&1
		/bin/pwd -P > /dev/null 2>&1
		exit 0
	)
	local rc=$?
	if [ $rc -ne 0 ]; then
		say "reuse $1: SKIP could not remove the working folder (step $rc)"
		rm -rf "$base"
		return 0
	fi
	rmdir "$base/a"
	# The inode is freed when the last reference goes; new folders then take
	# its block.
	sleep 1
	i=0
	while [ $i -lt 3000 ]; do
		mkdir "$base/n$i" || break
		if [ "$(inode "$base/n$i")" = "$old" ]; then
			reused="$base/n$i"
			break
		fi
		i=$((i + 1))
	done
	if [ -z "$reused" ]; then
		say "reuse $1: SKIP inode $old not reused after $i folders"
		rm -rf "$base"
		return 0
	fi
	expect="/boot/system/cache/tmp/${reused#/tmp/}"
	if ! real="$(cd "$reused" && /bin/pwd -P 2>&1)"; then
		say "reuse $1: FAIL getcwd in $reused (inode $old, folder $i): $real"
		REUSE_FAIL=$((REUSE_FAIL + 1))
	elif [ "$real" != "$expect" ]; then
		say "reuse $1: FAIL getcwd in $reused (inode $old, folder $i) gives $real"
		REUSE_FAIL=$((REUSE_FAIL + 1))
	else
		say "reuse $1: ok inode $old reused by folder $i, getcwd $real"
		REUSE_OK=$((REUSE_OK + 1))
	fi
	rm -rf "$base"
}

REUSE_OK=0
REUSE_FAIL=0
for round in 1 2 3 4 5; do
	reuse_round $round
done
if [ $REUSE_FAIL -gt 0 ]; then
	say "reuse FAIL $REUSE_FAIL of $((REUSE_OK + REUSE_FAIL)) reused folders"
elif [ $REUSE_OK -gt 0 ]; then
	say "reuse PASS $REUSE_OK reused folders"
else
	say "reuse SKIP no folder reused an inode"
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
round=1
while [ $round -le $ROUNDS ]; do
	pkgman install -y "$package" > "$work/install.log" 2>&1
	rc_in=$?
	sleep 2
	pkgman uninstall -y r5_getcwd_test > "$work/uninstall.log" 2>&1
	rc_out=$?
	say "package round $round: install exit $rc_in, uninstall exit $rc_out"
	if [ $rc_in -ne 0 ] || [ $rc_out -ne 0 ]; then
		say "package round $round: install: $(tail -3 "$work/install.log" | tr '\n' ' ')"
		say "package round $round: uninstall: $(tail -3 "$work/uninstall.log" | tr '\n' ' ')"
	fi
	# the checker keeps going in the time the failure lasted before
	sleep 10
	round=$((round + 1))
done
touch "$SHARE/pkgdone"
say "package rounds done"
