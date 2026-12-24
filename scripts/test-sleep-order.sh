#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of the parts of a sleep that need no hardware: the order of the
# steps and the way back, the calls with a limit, a processor that answers late,
# the clock, the gate in front of a disk, and what the programs hear
# (docs/POWER.md, section 6). What it does not run is in
# scripts/sleep-host/sleep_order_test.cpp. Takes about ten seconds.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
# On a Windows drive <string.h> would find the stand-in for <String.h>.
mkdir "$out/include"
cp "$root"/scripts/sleep-host/include/*.h "$out/include"
cp "$root/distro/kernel/headers/private/kernel/r5_sleep_order.h" \
	"$root/distro/kernel/headers/private/kernel/r5_sleep_worker.h" \
	"$root/distro/kernel/headers/private/kernel/r5_sleep_gate.h" \
	"$root/distro/kernel/headers/private/kernel/r5_rtc.h" \
	"$root/distro/kernel/headers/private/system/r5_sleep_request.h" \
	"$root/distro/power/lib/PowerTell.h" \
	"$root/distro/power/server/power_sleep.h" \
	"$root/distro/power/server/power_sleep.cpp" "$out/include"
for sanitizer in address,undefined thread; do
	g++ -std=c++17 -Wall -Wextra -Wno-unused-parameter -g -pthread \
		-fsanitize=$sanitizer -I"$out/include" -o "$out/test" \
		"$root/scripts/sleep-host/sleep_order_test.cpp" \
		"$out/include/power_sleep.cpp"
	echo "-- $sanitizer"
	"$out/test"
done
