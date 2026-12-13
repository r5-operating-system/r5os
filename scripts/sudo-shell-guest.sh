#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #5200 (sudo -s gives a root shell that works), session
# part. Run in WSL, after the image build:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_GUEST=scripts/sudo-shell-guest.sh \
#   TRTEST_ROOT=scripts/sudo-shell-root.sh \
#   TRTEST_EXTRA=BIN/sudo_shell_test \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# This part only waits for the desktop and collects. The checks run in
# scripts/sudo-shell-root.sh, as a test administrator in a pseudo terminal:
# sudo -s asks the password and gives a root prompt (id -u 0) on a
# terminal of its own; sleep 100, ^Z, bg, fg, ^C; after a window resize
# stty size follows; exit returns to the person's shell with echo and
# icanon on; sudo ls / | head works. sudo asks its password in the
# terminal (the administrator prompt on Sign in's screen is for programs
# with a window), so the test types it there, with echo off. OUT/notes.txt
# has one PASS or FAIL line per check, and the terminal transcript.
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
say start
n=0
while [ $n -lt 40 ] && ! hey application/x-vnd.Be-TSKB get Frame of Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 5
note "id: $(id)"
touch /tmp/sudo-shell/ready
n=0
while [ $n -lt 300 ] && [ ! -e /tmp/sudo-shell/finished ]; do
	sleep 2; n=$((n + 1))
done
[ -e /tmp/sudo-shell/finished ] || note "FAIL the root part did not finish"
note "== result"
cat /tmp/sudo-shell/result.txt >> "$out/notes.txt" 2>&1
note "== stderr"
cat /tmp/sudo-shell/stderr.txt >> "$out/notes.txt" 2>&1
note "== transcript"
cat /tmp/sudo-shell/transcript.txt >> "$out/notes.txt" 2>&1
sync; sleep 5
say done
