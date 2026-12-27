#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Build the test with two FFmpegs in one process (two-ffmpegs.cpp says why).
# In WSL, after distro/ffmpeg/build-ffmpeg.sh, with the same FFMPEG_WORK:
#
#   distro/ffmpeg/test/build.sh <output folder>
#
# On R5, with ffmpeg8 installed from HaikuPorts and an R5 build with r5_ffmpeg:
#
#   ./two-ffmpegs "$PWD/two-ffmpegs-addon"
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../pins.sh"
OUT=${1:?usage: build.sh <output folder>}
mkdir -p "$OUT"

# HaikuPorts' package of the same FFmpeg version, so of the same sonames.
PORTS_NAME=ffmpeg8-8.1.4-1-x86_64.hpkg
PORTS_SHA=5d141035352d09a9c69005a5df404c24822500926b7f59674723b75fa133579e

WORK=$FFMPEG_WORK/test
PORTS=$WORK/ffmpeg8
R5=$FFMPEG_WORK/install/boot/system
GXX=$HAIKU/generated.x86_64/cross-tools-x86_64/bin/x86_64-unknown-haiku-g++
KITS=$HAIKU/generated.x86_64/objects/haiku/x86_64/release/kits
ROOT=$HAIKU/generated.x86_64/objects/haiku/x86_64/release/system/libroot
PACKAGE=$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package/package

mkdir -p "$PORTS"
if [ ! -f "$WORK/$PORTS_NAME" ]; then
	curl -fL --retry 3 -o "$WORK/$PORTS_NAME" "$HP_CURRENT/$PORTS_NAME"
fi
echo "$PORTS_SHA  $WORK/$PORTS_NAME" | sha256sum -c -
LD_LIBRARY_PATH=$HAIKU/generated.x86_64/objects/linux/lib \
	"$PACKAGE" extract -C "$PORTS" "$WORK/$PORTS_NAME"

FLAGS="-O2 -Wall -Wextra -Werror -fPIC -I$R5/develop/headers/r5_ffmpeg"
for dir in "" support storage kernel; do
	FLAGS="$FLAGS -I$HAIKU/headers/os/$dir"
done
LINK="-L$KITS -L$ROOT -Wl,--unresolved-symbols=ignore-in-shared-libs"
"$GXX" $FLAGS -shared -o "$OUT/two-ffmpegs-addon" "$HERE/side.cpp" $LINK \
	"$R5/lib/libavcodec_r5.so" "$R5/lib/libavutil_r5.so"
"$GXX" $FLAGS -o "$OUT/two-ffmpegs" "$HERE/two-ffmpegs.cpp" "$HERE/side.cpp" \
	$LINK "$PORTS"/lib/libavcodec.so.62 "$PORTS"/lib/libavutil.so.60 -lbe
echo "built $OUT/two-ffmpegs and $OUT/two-ffmpegs-addon"
