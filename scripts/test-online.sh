#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of the Online Accounts Kit's sign-in at a server the person chose
# (distro/online/ServerSignIn.cpp), with the real BHttpRequest and BJson, and a
# made-up server on 127.0.0.1 (scripts/net-host). It reads headers, sources and
# the host libraries of the last build from the Haiku tree, and changes nothing
# there. About a minute. No server of anybody is contacted.
#
#   scripts/test-online.sh
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
haiku=${HAIKU:-$HOME/r5os/haiku}
out=$(mktemp -d)
server=
trap '[ -z "$server" ] || kill "$server"; rm -rf "$out"' EXIT

mkdir -p "$out/home/r5-online"
copy() { tr -d '\r' < "$1" > "$out/$(basename "$1")"; }
for file in "$root"/distro/online/*.cpp "$root"/distro/online/*.h \
	"$root/distro/security/SecureBuffer.cpp" "$root/distro/security/Random.cpp" \
	"$root/scripts/net-host/online_test.cpp" "$root/scripts/net-host/fake_mastodon.py"; do
	copy "$file"
done
mkdir "$out/monocypher"
tr -d '\r' < "$root/distro/security/monocypher/monocypher.h" > "$out/monocypher/monocypher.h"
cp "$out/monocypher/monocypher.h" "$out/"
tr -d '\r' < "$root/distro/security/monocypher/monocypher.c" > "$out/monocypher.cpp"
# shellcheck source=scripts/net-host/build.sh
. "$root/scripts/net-host/build.sh"
net_host_build "$out/online_test" "$out"/*.cpp

export NET_HOST_HOME="$out/home" NET_HOST_LOG="$out/log"
: > "$NET_HOST_LOG"
python3 -I "$out/fake_mastodon.py" "$NET_HOST_LOG" > "$out/port" &
server=$!
while [ ! -s "$out/port" ]; do sleep 0.1; done
timeout 300 "$out/online_test" "$(cat "$out/port")"
