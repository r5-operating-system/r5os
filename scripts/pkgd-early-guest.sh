#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# #5393, session part: it runs after Sign in, so the boot reached Sign in
# and the desktop. It waits for the root part (scripts/pkgd-early-root.sh),
# copies its notes, looks for package_daemon and for a debugger line in the
# syslog, and takes a screenshot. Run:
#
#   TRTEST_GUEST=scripts/pkgd-early-guest.sh \
#   TRTEST_ROOT=scripts/pkgd-early-root.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# OUT/notes.txt ends with "RESULT PASS" when pkgman installed and removed
# the package and package_daemon kept running.
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
say start
note "== reached Sign in and the desktop"
n=0
while [ $n -lt 40 ] && ! hey application/x-vnd.Be-TSKB get Frame of Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
note "Deskbar answered after about $((n * 2)) s"

n=0
while [ $n -lt 150 ] && ! grep -q "^RESULT" /tmp/pkgd-early/root.txt 2> /dev/null; do
	sleep 2; n=$((n + 1))
done
note "== root part"
cat /tmp/pkgd-early/root.txt >> "$out/notes.txt" 2>&1 \
	|| note "no notes from the root part"
note "-- pkgman install"
cat /tmp/pkgd-early/install.txt >> "$out/notes.txt" 2>&1
note "-- pkgman uninstall"
cat /tmp/pkgd-early/uninstall.txt >> "$out/notes.txt" 2>&1

note "== session"
note "package_daemon teams: $(ps | grep -c '[p]ackage_daemon')"
note "debugger lines in the syslog: $(grep -c 'entered the debugger' /var/log/syslog 2> /dev/null)"
grep -n 'entered the debugger\|HandleGetLocationInfoRequest\|_InitPackages' \
	/var/log/syslog >> "$out/notes.txt" 2> /dev/null
sleep 3
say "shot desktop"
sleep 3
result=$(grep "^RESULT" /tmp/pkgd-early/root.txt 2> /dev/null)
note "${result:-RESULT FAIL (the root part did not finish)}"
say "${result:-RESULT FAIL}"
sync; sleep 3
say done
