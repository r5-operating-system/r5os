#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# #6505: the events app_server keeps for a program whose port is full
# (WaitingEvents.h), on the host, in the way of
# scripts/test-painter-detached.sh. Reads the WSL Haiku tree after a build,
# writes only to the output folder.
#
#   scripts/test-waiting-events.sh <haiku tree> <output folder>
set -u
W=$(cd "$(dirname "$0")/.." && pwd)
H=${1:?haiku tree}
OUT=${2:?output folder}
G=$H/generated.x86_64
K=$G/objects/haiku/x86_64/release/kits
CXX=$G/cross-tools-x86_64/bin/x86_64-unknown-haiku-g++
mkdir -p "$OUT"
rm -f "$OUT/test.o"

I=(-iquote "$W/distro/desktop/src/servers/app"
	-isystem "$W/distro/rest/headers/os/interface")
for d in app shared support interface system system/arch/x86_64; do
	I+=(-I"$H/headers/private/$d")
done
"$CXX" -O1 -g -c -Wall -Wno-multichar -Wno-ctor-dtor-privacy -fPIC \
	-ffunction-sections -fdata-sections -DARCH_x86_64 "${I[@]}" \
	-I"$H/headers/private" "$W/scripts/test-waiting-events.cpp" \
	-o "$OUT/test.o" || exit 1

# The rest of libbe is not called, so its names stay without an address.
g++ -no-pie -o "$OUT/test-waiting-events" "$OUT/test.o" \
	"$K"/app/{Message,Messenger,MessageUtils}.o \
	"$K"/interface/{Point,Rect}.o \
	"$K"/support/{List,PointerList,DataIO,BlockCache}.o \
	-Wl,--gc-sections -Wl,--unresolved-symbols=ignore-all \
	-Wl,-z,muldefs || exit 1
timeout 20 "$OUT/test-waiting-events"
status=$?
[ $status -eq 0 ] || echo "FAILED, exit $status"
exit $status
