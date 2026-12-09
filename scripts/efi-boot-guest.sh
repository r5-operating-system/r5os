#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Session part of scripts/efi-boot-root.sh (STAB_GUEST): the signed-in
# person, who is not uid 0 after the first Sign in, must not reach the
# variables. The root script does the rest and ends the run with
# "stab: done" after the restart.
mkdir /tmp/efiboot.lock 2>/dev/null || exit 0
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
say start
T=/boot/home/users/user/stabtests/efi_boot_test
say "session uid $(id -u)"
if [ "$(id -u)" != "0" ]; then
	out=$("$T" list 2>&1 | head -1)
	case "$out" in
		*"not allowed"*|*"ermission"*) say "PASS session cannot open the device ($out)" ;;
		*) say "FAIL session opened the device: $out" ;;
	esac
	out=$("$T" next 0000 2>&1)
	case "$out" in
		*"not allowed"*|*"ermission"*) say "PASS session cannot set BootNext ($out)" ;;
		*) say "FAIL session set BootNext: $out" ;;
	esac
fi
echo done > /boot/home/users/user/efiboot.session
