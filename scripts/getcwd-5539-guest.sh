#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# GitHub #5539, the checker: run by qemu-stability-tests.py as STAB_GUEST,
# after Sign in, as the signed-in account. Sits in a folder under /tmp and
# checks getcwd() every 100 ms while getcwd-5539-root.sh (STAB_ROOT)
# installs and uninstalls a package. Each check also makes a new folder,
# as the Godot E3 probe did, and checks getcwd() there.
# Writes "stab:" lines to the serial port. The first argument (the stress
# time of the harness) is not used.
#
#   STAB_GUEST=scripts/getcwd-5539-guest.sh \
#   STAB_ROOT=scripts/getcwd-5539-root.sh \
#   STAB_FILES=getcwd-5539-guest.sh STAB_DEADLINE=1800 \
#   python3 scripts/qemu-stability-tests.py IMAGE OUT scripts
# (STAB_FILES only because the harness wants one file to plant.)

mkdir /tmp/stabtest.lock 2>/dev/null || exit 0

SHARE=/tmp/r5-5539
# The root script first runs its reuse rounds (minutes in QEMU), then the
# package rounds. WAIT is how long the checker waits for those to begin
# (pkgstart), LIMIT how long it then gives the ten package rounds. Both
# together, plus the boot and Sign in, stay under STAB_DEADLINE=1800.
WAIT=900
LIMIT=480

say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }

say "start"
i=0
while [ ! -d "$SHARE" ] && [ $i -lt 120 ]; do
	sleep 1
	i=$((i + 1))
done

home_dir="$(mktemp -d /tmp/r5-5539-sit-XXXXXX)" || {
	say "5539 checker FAIL mktemp"
	say "done"
	exit 1
}
expect="/boot/system/cache/tmp/${home_dir#/tmp/}"
cd "$home_dir" || exit 1
touch "$SHARE/ready"

checks=0
broken=0
start=$(date +%s)
pkgstart=""
while [ ! -f "$SHARE/pkgdone" ]; do
	now=$(date +%s)
	if [ -z "$pkgstart" ]; then
		if [ -f "$SHARE/pkgstart" ]; then
			pkgstart=$now
		elif [ $((now - start)) -ge $WAIT ]; then
			break
		fi
	elif [ $((now - pkgstart)) -ge $LIMIT ]; then
		break
	fi
	checks=$((checks + 1))
	# the folder this process sits in
	if ! real="$(/bin/pwd -P 2>&1)" || [ "$real" != "$expect" ]; then
		broken=$((broken + 1))
		if [ $broken -le 10 ]; then
			say "5539 checker BROKEN at check $checks in $expect: $real"
			say "5539 checker BROKEN inside: $(ls -di . .. 2>&1 | tr '\n' ' '); /tmp is $(ls -di /boot/system/cache/tmp 2>&1)"
		fi
	fi
	# a new folder
	if new="$(mktemp -d /tmp/r5-5539-new-XXXXXX 2>&1)"; then
		want="/boot/system/cache/tmp/${new#/tmp/}"
		if ! real="$(cd "$new" && /bin/pwd -P 2>&1)" || [ "$real" != "$want" ]; then
			broken=$((broken + 1))
			if [ $broken -le 10 ]; then
				say "5539 checker BROKEN at check $checks in new $want: $real"
				say "5539 checker BROKEN inside: $(cd "$new" && ls -di . .. 2>&1 | tr '\n' ' '); /tmp is $(ls -di /boot/system/cache/tmp 2>&1)"
			fi
		fi
		rmdir "$new"
	fi
	sleep 0.1
done

if [ $broken -gt 0 ]; then
	say "5539 checker FAIL $broken broken of $checks checks"
elif [ ! -f "$SHARE/pkgdone" ] && [ -z "$pkgstart" ]; then
	say "5539 checker NOT TESTED: the package rounds did not begin in $WAIT s ($checks checks, none broken)"
elif [ ! -f "$SHARE/pkgdone" ]; then
	say "5539 checker FAIL no end of the package rounds $LIMIT s after they began ($checks checks, none broken)"
elif [ ! -f "$SHARE/pkgok" ]; then
	say "5539 checker NOT TESTED: the package rounds failed ($checks checks, none broken)"
else
	say "5539 checker PASS $checks checks, none broken"
fi
cd /
rmdir "$home_dir"
say "done"
