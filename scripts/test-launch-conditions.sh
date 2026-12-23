#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of the conditions in launch files (issue #5668):
# scripts/launch-host/conditions_test.cpp. It reads headers, two unchanged
# Haiku sources and the host libraries of the last build from the Haiku tree,
# and changes nothing there. About 5 seconds.
#
#   scripts/test-launch-conditions.sh          this tree: must pass
#   scripts/test-launch-conditions.sh <dir>    SettingsParser.cpp and
#                                              Conditions.cpp from <dir>
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
haiku=${HAIKU:-$HOME/r5os/haiku}
libraries=$haiku/generated.x86_64/objects/linux/lib
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
sources=${1:-$root/distro/rest/src/servers/launch}
cp "$sources/SettingsParser.cpp" "$sources/Conditions.cpp" \
	"$haiku/src/servers/launch/SettingsParser.h" \
	"$haiku/src/servers/launch/Conditions.h" \
	"$haiku/src/servers/launch/Utility.h" \
	"$haiku/headers/private/shared/DriverSettingsMessageAdapter.h" \
	"$haiku/src/kits/shared/DriverSettingsMessageAdapter.cpp" \
	"$root/scripts/launch-host/NetworkWatcher.h" \
	"$root/scripts/launch-host/conditions_test.cpp" "$out/"
includes="-I$out"
for folder in build build/os build/os/app build/os/interface build/os/support build/os/storage \
	build/os/kernel build/os/drivers build/private/support \
	build/private/shared private/shared; do
	includes="$includes -I$haiku/headers/$folder"
done
g++ -std=c++17 -w -DTEST_HAIKU -DHAIKU_HOST_PLATFORM_LINUX \
	-include "$haiku/headers/build/BeOSBuildCompatibility.h" $includes \
	-o "$out/conditions_test" "$out"/*.cpp \
	-L"$libraries" -Wl,-rpath,"$libraries" -lbe_build -lroot_build
mkdir -p "$out/files/boot/system/settings"
"$out/conditions_test" "$root/distro/rest/data/launch/r5-time" "$out/files"
