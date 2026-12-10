#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# GitHub #3933: apps that quit while app_server still closes their windows.
# Planted as /boot/home/users/user/stabtest by scripts/qemu-stability-tests.py:
#   STAB_GUEST=scripts/app-quit-stress-guest.sh \
#   STAB_FILES="app_quit_stress window_stress" \
#   qemu-stability-tests.py IMAGE OUT TESTS [window_stress-seconds]
# Runs in the signed-in session; every line for the host starts with
# "stab:" and goes to /dev/dprintf (the serial port).
mkdir /tmp/stabtest.lock 2>/dev/null || exit 0
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
SECONDS_STRESS="${1:-120}"
T=/boot/home/users/user/stabtests
say start
sleep 5
screenmode 1280 800 32 >/dev/null 2>&1
say "app_server before: $(ps | grep app_server | head -1)"

# 1. 150 client teams, 16 at a time, with the blocker (at most 15 minutes);
# the blocker picture is capped (a 2048-op picture ran app_server out of
# memory under Skia)
APP_QUIT_STRESS_MAX_OPS="${APP_QUIT_STRESS_MAX_OPS:-256}" \
	"$T/app_quit_stress" 150 16 900 2>&1 | while IFS= read -r line; do
	say "aq $line"
done
say shot after-app-quit
# the window that the app now waits for, instead of freeing it
say "slow windows waited for: $(grep -c "doesn't respond after 3 s" \
	/var/log/syslog 2>/dev/null)"

# 2. the same without the blocker, more teams at once
"$T/app_quit_stress" 200 8 400 --no-blocker 2>&1 | while IFS= read -r line; do
	say "aq-fast $line"
done

# 3. window_stress
"$T/window_stress" "$SECONDS_STRESS" 4 2>&1 | while IFS= read -r line; do
	say "ws $line"
done

say "app_server after: $(ps | grep app_server | head -1)"
ls /boot/system/cache/debug 2>/dev/null | head -5 | while IFS= read -r line; do
	say "debug-report $line"
done
grep "doesn't respond\|ServerWindow" /var/log/syslog 2>/dev/null | tail -5 |
	while IFS= read -r line; do
		say "syslog $line"
	done
say shot end
sync
say done
