#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of the power service's list of holds (issue #5596), with a few
# stand-ins for libbe (scripts/power-host). Takes a few seconds.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
# On a Windows drive <string.h> would find the stand-in for <String.h>.
cp -r "$root/scripts/power-host/include" "$out/include"
g++ -std=c++17 -Wall -g -fsanitize=address,undefined \
	-I"$out/include" -I"$root/distro/power/server" \
	-iquote "$root/distro/power/lib" -idirafter "$root/distro/power/lib" \
	-o "$out/test" "$root/scripts/power-host/power_holds_test.cpp" \
	"$root/distro/power/server/power_holds.cpp"
"$out/test"
