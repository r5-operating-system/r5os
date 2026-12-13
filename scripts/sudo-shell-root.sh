#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Root part of the #5200 check (sudo -s gives a root shell that works),
# run by scripts/qemu-tracker-cleanup.py as TRTEST_ROOT. The session part,
# scripts/sudo-shell-guest.sh, says when the desktop is up; then this runs
# sudo_shell_test (distro/tests/sudo/sudo_shell_test.cpp) as root. That
# program adds a test administrator with a random password that stays in
# its memory, types sudo -s and the checks into a pseudo terminal as that
# person, and deletes the account again. It waits for the desktop so that
# the extra account cannot change what Enter does at Sign in.
out=/tmp/sudo-shell
mkdir -p "$out"
chmod 1777 "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
n=0
while [ $n -lt 300 ] && [ ! -e "$out/ready" ]; do
	sleep 2; n=$((n + 1))
done
T=/tmp/sudo_shell_test
cp /boot/home/users/user/sudo_shell_test "$T" && chmod 755 "$T"
"$T" "$out/transcript.txt" > "$out/result.txt" 2> "$out/stderr.txt"
echo "exit $?" >> "$out/result.txt"
chmod 644 "$out"/*.txt
while read -r line; do
	say "sudo-shell $line"
done < "$out/result.txt"
touch "$out/finished"
