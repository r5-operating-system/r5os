#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# The compose-slot race at Sign in (6 Dec 2026). Planted as /boot/home/users/user/stabtest
# by scripts/qemu-stability-tests.py, together with
# scripts/desktop-switch-root.sh as STAB_ROOT:
#   STAB_GUEST=scripts/desktop-switch-guest.sh \
#   STAB_ROOT=scripts/desktop-switch-root.sh \
#   STAB_FILES="window_stress app_quit_stress desktop_switch_stress" \
#   STAB_DEADLINE=2700 qemu-stability-tests.py IMAGE OUT TESTS
# Runs in the signed-in session: tells the root script which uid signed in,
# then waits until it has done the switches.
mkdir /tmp/stabtest.lock 2>/dev/null || exit 0
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
say start
say "signed in as uid $(id -u)"
id -u > /boot/home/users/user/stab-uid
waited=0
while [ ! -e /boot/home/users/user/stab-switch-done ] && [ "$waited" -lt 2400 ]; do
	sleep 10
	waited=$((waited + 10))
done
say shot end
say done
