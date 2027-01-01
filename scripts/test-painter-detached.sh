#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# #5907: the real Painter.cpp of app_server without a buffer, on the host.
# Painter.cpp and the test are compiled with R5's cross compiler; R5 and Linux
# have the same calling convention and object format on x86_64, so the host
# links and runs them. Reads the WSL Haiku tree after a build, writes only to
# the output folder.
#
#   scripts/test-painter-detached.sh <haiku tree> <output folder> [Painter.cpp]
#
# Without the third argument it tests this checkout's Painter.cpp; another one
# (git show <commit>:distro/app_server/drawing/Painter/Painter.cpp) shows what
# that version did. For case 8 (#6506) with the bitmap code of before that,
# give also a checkout's distro/app_server/drawing/Painter/bitmap_painter as
# BITMAP_PAINTER.
set -u
W=$(cd "$(dirname "$0")/.." && pwd)
H=${1:?haiku tree}
OUT=${2:?output folder}
PAINTER=${3:-$W/distro/app_server/drawing/Painter/Painter.cpp}
G=$H/generated.x86_64
O=$G/objects/haiku/x86_64/release
CXX=$G/cross-tools-x86_64/bin/x86_64-unknown-haiku-g++
A=$W/distro/app_server
S=$H/src/servers/app
mkdir -p "$OUT"
rm -f "$OUT"/*.o

I=()
[ -n "${BITMAP_PAINTER:-}" ] && I+=(-iquote "$BITMAP_PAINTER")
for d in $A/drawing/Painter $A/drawing/Painter/bitmap_painter \
		$A/drawing/Painter/drawing_modes $A/drawing $A/font $A \
		$S/drawing/Painter $S/drawing/Painter/bitmap_painter \
		$S/drawing/Painter/drawing_modes $S/drawing $S/font $S; do
	I+=(-iquote "$d")
done
for d in app graphics interface shared graphics/common system \
		textencoding; do
	I+=(-I"$H/headers/private/$d")
done
I+=(-I"$H/headers/private/system/arch/x86_64" -I"$H/headers/private"
	-I"$H/headers/libs/agg")
for d in "$G"/build_packages/freetype*/develop/headers/freetype2; do
	I+=(-I"$d")
done

compile() {
	"$CXX" -O1 -g -c -w -fPIC -ffunction-sections -fdata-sections \
		-DARCH_x86_64 "${I[@]}" "$1" -o "$2" || exit 1
}
# from the output folder, so that it includes this checkout's PixelFormat.h
cp "$S/drawing/Painter/drawing_modes/PixelFormat.cpp" "$OUT/PixelFormat.cpp"
# compMix() and compOp() of the GPU's shader, as C++ for case 7
awk '/^int compMix\(/ { on = 1 } /^\)SKSL";/ { on = 0 } on' \
	"$A/skia/SkiaShaders.h" | sed 's/^int4* comp/static &/' \
	> "$OUT/shader_comp_op.h"
grep -q 'compOp(int op' "$OUT/shader_comp_op.h" || exit 1
I+=(-iquote "$A/skia" -iquote "$OUT")
compile "$PAINTER" "$OUT/Painter.o" &
compile "$OUT/PixelFormat.cpp" "$OUT/PixelFormat.o" &
compile "$A/skia/SkiaRasterBlend.cpp" "$OUT/SkiaRasterBlend.o" &
compile "$W/scripts/test-painter-detached.cpp" "$OUT/test.o" &
wait
for o in Painter PixelFormat SkiaRasterBlend test; do
	[ -f "$OUT/$o.o" ] || exit 1
done

# Painter's text and bitmap code asks for the rest of app_server; the test
# never calls it, so those names stay without an address.
g++ -no-pie -o "$OUT/test-painter-detached" "$OUT/test.o" "$OUT/Painter.o" \
	"$OUT/PixelFormat.o" "$OUT/SkiaRasterBlend.o" \
	"$O"/servers/app/drawing/Painter/libpainter.a \
	"$O"/servers/app/drawing/PatternHandler.o \
	"$O"/kits/interface/{Region,RegionSupport,Rect,Point,Size,AffineTransform,Gradient,GradientLinear}.o \
	"$O"/kits/support/{Archivable,Flattenable,List,PointerList}.o \
	"$O"/servers/app/{IntRect,IntPoint}.o "$O"/libs/agg/libagg.a \
	-Wl,--gc-sections -Wl,--unresolved-symbols=ignore-all \
	-Wl,-z,muldefs || exit 1

fail=0
for t in 0 1 2 3 4 5 6 7 8; do
	timeout 20 "$OUT/test-painter-detached" $t
	status=$?
	if [ $status -ne 0 ]; then
		echo "case $t: FAILED, exit $status$([ $status = 139 ] \
			&& echo ' (segment violation)')"
		fail=1
	fi
done
exit $fail
