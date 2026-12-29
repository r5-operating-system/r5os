#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of Time's NTP client: scripts/ntp-host/ntp_test.cpp. No root and
# no network needed; about 4 seconds.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
src=$root/distro/rest/src/preferences/time
mkdir "$out/time"
cp "$src/ntp.cpp" "$out/time/"
# ntp.h is Haiku's and is not in distro/.
cat > "$out/time/ntp.h" <<END
#include <OS.h>
status_t ntp_update_time(const char*, const char**, int32*);
END
g++ -std=c++17 -Wall -pthread -I"$root/scripts/ntp-host/include" \
	-I"$out/time" -o "$out/ntp_test" \
	"$root/scripts/ntp-host/ntp_test.cpp" "$out/time/ntp.cpp"
"$out/ntp_test"
