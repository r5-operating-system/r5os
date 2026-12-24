#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #5596 (holds while the power service is busy). Run as
# root by a launch job of scripts/qemu-stability-tests.py (STAB_ROOT), with
# power_hold_test of scripts/build-stability-tests.sh planted in
# /boot/home/users/user/stabtests. Expected: only PASS lines, then "stab: done".
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
sleep 10
/boot/home/users/user/stabtests/power_hold_test > /tmp/power-hold.txt 2>&1
code=$?
while IFS= read -r line; do say "$line"; done < /tmp/power-hold.txt
[ $code -eq 0 ] && say "5596 PASS" || say "5596 FAIL exit $code"
say done
