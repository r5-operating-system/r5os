#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# #6503: the real ServerPicture.cpp of app_server with nested pictures, on the
# host, in the way of scripts/test-painter-detached.sh. Reads the WSL Haiku
# tree after a build, writes only to the output folder.
#
#   scripts/test-server-picture.sh <haiku tree> <output folder> [source folder]
#
# The source folder has ServerPicture.cpp and ServerPicture.h; without it, this
# checkout's are tested. With those from before #6503, cases 0 to 2 fail, and
# case 3 as well.
set -u
W=$(cd "$(dirname "$0")/.." && pwd)
H=${1:?haiku tree}
OUT=${2:?output folder}
SRC=${3:-$W/distro/rest/src/servers/app}
G=$H/generated.x86_64
K=$G/objects/haiku/x86_64/release/kits
CXX=$G/cross-tools-x86_64/bin/x86_64-unknown-haiku-g++
mkdir -p "$OUT"
rm -f "$OUT"/*.o

I=()
for r in "$SRC" "$W/distro/rest/src/servers/app" \
		"$W/distro/desktop/src/servers/app" "$W/distro/app_server" \
		"$H/src/servers/app"; do
	for d in "" /drawing /drawing/Painter /font /skia; do
		[ -d "$r$d" ] && I+=(-iquote "$r$d")
	done
done
for d in app graphics interface shared storage support system \
		system/arch/x86_64; do
	I+=(-I"$H/headers/private/$d")
done
I+=(-I"$H/headers/private" -I"$H/headers/libs/agg")
for d in "$G"/build_packages/freetype*/develop/headers/freetype2; do
	I+=(-I"$d")
done
grep -q "NestCopies" "$SRC/ServerPicture.h" 2>/dev/null \
	&& I+=(-DHAS_NEST_COPIES)

compile() {
	"$CXX" -O1 -g -c -w -fPIC -ffunction-sections -fdata-sections \
		-DARCH_x86_64 "${I[@]}" "$1" -o "$2" || exit 1
}
compile "$SRC/ServerPicture.cpp" "$OUT/ServerPicture.o" &
compile "$W/scripts/test-server-picture.cpp" "$OUT/test.o" &
wait
[ -f "$OUT/ServerPicture.o" ] && [ -f "$OUT/test.o" ] || exit 1

# The rest of app_server is not called, so its names stay without an address.
g++ -no-pie -o "$OUT/test-server-picture" "$OUT/test.o" \
	"$OUT/ServerPicture.o" \
	"$K"/interface/{PicturePlayer,PictureDataWriter,Point,Rect}.o \
	"$K"/support/{DataIO,List,PointerList,Referenceable}.o \
	-Wl,--gc-sections -Wl,--unresolved-symbols=ignore-all \
	-Wl,-z,muldefs || exit 1

fail=0
for t in 0 1 2 3; do
	(ulimit -v 4000000; timeout 20 "$OUT/test-server-picture" $t)
	status=$?
	if [ $status -ne 0 ]; then
		echo "case $t: FAILED, exit $status$([ $status = 139 ] \
			&& echo ' (segment violation)')"
		fail=1
	fi
done
exit $fail
