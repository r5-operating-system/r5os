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
# The terminal transcript, for the serial log: the test already writes
# ******** in place of the password; escape codes and carriage returns are
# dropped, and at most 400 lines go out.
tr -d '\r' < "$out/transcript.txt" | sed 's/\x1b\[[0-9;?]*[A-Za-z]//g' \
	| tr -cd '\11\12\40-\176' | head -400 | while IFS= read -r line; do
	say "sudo-shell transcript: $line"
done
while IFS= read -r line; do
	say "sudo-shell stderr: $line"
done < "$out/stderr.txt"
# What is left of the test administrator, if anything.
if id sudotest > /dev/null 2>&1; then
	say "sudo-shell leftover: the account stays: $(id sudotest 2>&1)"
	ps 2> /dev/null | grep -i -e bash -e sudo | head -20 | while IFS= read -r line; do
		say "sudo-shell leftover process: $line"
	done
fi
# #5390: the test prints PASS or FAIL home-removed and bystander-kept;
# here only what is left, and Login's own lines, for the serial log.
grep "Login: deleting account" /var/log/syslog 2> /dev/null | tail -4 \
	| while IFS= read -r line; do
	say "sudo-shell syslog: $line"
done
for home in /boot/home/users/sudotest /boot/home/users/bystander; do
	[ -e "$home" ] || continue
	say "sudo-shell leftover: $home stays"
	grep "Login:" /var/log/syslog 2> /dev/null | tail -40 \
		| while IFS= read -r line; do
		say "sudo-shell syslog: $line"
	done
	find "$home" 2> /dev/null | head -15 | while IFS= read -r line; do
		say "sudo-shell left in home: $(ls -ld "$line" 2>&1)"
	done
done
if id bystander > /dev/null 2>&1; then
	say "sudo-shell leftover: the account stays: $(id bystander 2>&1)"
fi
touch "$out/finished"
