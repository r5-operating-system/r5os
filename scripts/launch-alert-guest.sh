#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# An alert about a program that does not start holds up no other launch.
# Planted by scripts/qemu-stability-tests.py:
#   STAB_GUEST=scripts/launch-alert-guest.sh STAB_FILES="app_quit_stress" \
#   qemu-stability-tests.py IMAGE OUT TESTS
# (STAB_FILES only because the harness wants one; it is not used.)
# "hey Tracker load" sends Tracker the same B_REFS_RECEIVED as the Deskbar
# menu. Every line for the host starts with "stab:".
mkdir /tmp/stabtest.lock 2>/dev/null || exit 0
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
D=/tmp/launch-alert
mkdir -p "$D"

alerts() {
	n=$(hey -o Tracker count Window 2>/dev/null | head -1)
	echo "${n:-0}"
}

# check NAME APP: with an alert open, APP must start
check() {
	hey Tracker load "file(/boot/system/apps/$2)" > /dev/null 2>&1 &
	n=0
	while [ $n -lt 20 ]; do
		if ps | grep -q "^/boot/system/apps/$2 "; then
			say "PASS $1: $2 started after $n s with the alert open"
			return
		fi
		sleep 1
		n=$((n + 1))
	done
	say "FAIL $1: $2 did not start in 20 s"
}

say start
n=0
while ! hey Tracker get Name > /dev/null 2>&1 && [ $n -lt 60 ]; do
	sleep 2
	n=$((n + 1))
done
sleep 10
before=$(alerts)

# 1. An executable that is none: "Could not open"
echo "no program" > "$D/broken"
chmod 755 "$D/broken"
settype -t application/x-vnd.be-elfexecutable "$D/broken" 2> /dev/null
hey Tracker load "file($D/broken)" > /dev/null 2>&1 &
sleep 6
after=$(alerts)
say "windows of Tracker: $before, with the alert $after"
[ "$after" -gt "$before" ] || say "FAIL no alert for the broken program"
say shot program-alert
check program StyledEdit

# 2. A link to nothing: "There was an error resolving the link"
ln -s "$D/gone" "$D/link"
hey Tracker load "file($D/link)" > /dev/null 2>&1 &
sleep 6
last=$(alerts)
say "windows of Tracker with the second alert: $last"
say shot link-alert
check link ShowImage

say shot end
sync
say done
