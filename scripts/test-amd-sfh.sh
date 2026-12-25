#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of the AMD Sensor Fusion Hub driver (docs/design/TOUCH.md, 4.4):
# the commands and answers of docs/specs/AMD-SFH-SPEC.md, starting and
# stopping with a hub that is played, the values, and which edge of the
# screen is down. What needs the kernel (locks, sleep, shutdown, the page) is
# not run. Takes a few seconds.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
g++ -std=c++17 -Wall -Wextra -g -fsanitize=address,undefined \
	-fno-sanitize-recover=all \
	-I"$root/scripts/amd-sfh-host/include" \
	-I"$root/distro/kernel/headers/private/drivers" \
	-I"$root/distro/kernel/src/add-ons/kernel/drivers/sensor/amd_sfh" \
	-o "$out/test" "$root/scripts/amd-sfh-host/amd_sfh_test.cpp"
"$out/test"
