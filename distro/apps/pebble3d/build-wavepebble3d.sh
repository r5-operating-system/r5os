#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Cross-build the demo WavePebble 3D and pack it as the package wavepebble3d
# (docs/design/PEBBLE-3D.md). Run in WSL after a Haiku build: it needs the
# cross tools, and the Vulkan headers and libvulkan that build-vkcube.sh
# uses (~/r5os/mesa-build).
#
# Jolt Physics 5.7.0 (MIT, Copyright 2021 Jorrit Rouwe) comes from its
# release tarball, fetched by sha256, with one R5 change: jolt-haiku.patch
# (Core.h takes the BSD branch on R5). It is compiled here as a static
# library and linked into the program, so the package has one program and
# no Jolt library. Licence report: THIRD_PARTY_NOTICES.md, "Jolt Physics
# (WavePebble 3D)".
#
# The shaders are not compiled here: pebble3d_spv.h is written by
# make-shaders.sh and committed. The stone is R5Pebble3D.h, written by
# scripts/generate-r5-artwork.py.
#
# Output: distro/packages/x86_64/wavepebble3d-<ver>-<rev>-x86_64.hpkg. It
# installs the program in /boot/system/demos and links it into the
# Deskbar's Demos menu, as VulkanTeapot does. Publishing follows
# distro/packages/README.md and needs the owner's OK; only then does the
# image list it (distro/UserBuildConfig, AddHaikuImageSystemPackages).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
HERE="$ROOT/distro/apps/pebble3d"
# SPDX-SnippetBegin
# SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
HAIKU=${HAIKU:-$HOME/r5os/haiku}
SRCROOT=${SRCROOT:-$HOME/r5os/mesa-build}
WORKROOT=${WORKROOT:-$HOME/r5os/wavepebble3d-build}
# SPDX-SnippetEnd

VER=1.0.0
# SPDX-SnippetBegin
# SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
# 2: the pebble in perspective as the program icon (#5718)
# 3: the pointer and the counter follow the display scale
REV=3
# SPDX-SnippetEnd
JOLT_VER=5.7.0
JOLT_TARBALL="$WORKROOT/JoltPhysics-${JOLT_VER}.tar.gz"
JOLT_URL="https://github.com/jrouwe/JoltPhysics/archive/refs/tags/v${JOLT_VER}.tar.gz"
JOLT_SHA=9a0a405f2375dc4bd9f72486c56e1cbc7794c6a62e42fc48fadea45dfc93dacc
JOLT="$WORKROOT/JoltPhysics-${JOLT_VER}"

OUT_DIR="$ROOT/distro/packages/x86_64"
OUT="$OUT_DIR/wavepebble3d-${VER}-${REV}-x86_64.hpkg"
OBJ="$WORKROOT/obj"
STAGE="$WORKROOT/package"

CROSS="$HAIKU/generated.x86_64/cross-tools-x86_64/bin"
TRIPLET=x86_64-unknown-haiku
CXX="$CROSS/$TRIPLET-g++"
AR="$CROSS/$TRIPLET-ar"
STRIP="$CROSS/$TRIPLET-strip"
READELF="$CROSS/$TRIPLET-readelf"
TOOLDIR="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools"
PKG="$TOOLDIR/package/package"
RC="$TOOLDIR/rc/rc"
XRES="$TOOLDIR/xres"
MIMESET="$TOOLDIR/mimeset"
MIMEDB="$HAIKU/generated.x86_64/objects/common/data/mime_db/mime_db"
export LD_LIBRARY_PATH="$HAIKU/generated.x86_64/objects/linux/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
SYS="$SRCROOT/sysroot"
VULKAN_HEADERS="$SRCROOT/vulkan-headers-r5/install/include"

for tool in "$CXX" "$AR" "$STRIP" "$READELF" "$PKG" "$RC" "$XRES" "$MIMESET"; do
	if [[ ! -x "$tool" ]]; then
		echo "ERROR: missing $tool (build the Haiku tree first)" >&2
		exit 1
	fi
done
for needed in "$MIMEDB" "$VULKAN_HEADERS/vulkan/vulkan_core.h" "$SYS/develop/lib/libvulkan.so" \
		"$ROOT/distro/desktop/headers/private/interface/R5Pebble3D.h" "$HERE/pebble3d_spv.h"; do
	if [[ ! -e "$needed" ]]; then
		echo "ERROR: missing $needed" >&2
		exit 1
	fi
done

mkdir -p "$WORKROOT" "$OUT_DIR"
if ! echo "$JOLT_SHA  $JOLT_TARBALL" | sha256sum -c --status 2>/dev/null; then
	curl -fL --retry 3 -o "$JOLT_TARBALL" "$JOLT_URL"
fi
echo "$JOLT_SHA  $JOLT_TARBALL" | sha256sum -c -
rm -rf "$JOLT" "$OBJ"
tar -xzf "$JOLT_TARBALL" -C "$WORKROOT"
[[ -f "$JOLT/Jolt/Jolt.h" ]] || { echo "ERROR: Jolt/Jolt.h missing in the tarball" >&2; exit 1; }
(cd "$JOLT" && patch -p1 --forward < "$HERE/jolt-haiku.patch")
grep -q '__HAIKU__' "$JOLT/Jolt/Core/Core.h" \
	|| { echo "ERROR: jolt-haiku.patch did not apply" >&2; exit 1; }

# The vulkan_r5.h of this tree next to vulkan_core.h, as build-vkcube.sh
# does, but in a folder of our own.
INCLUDE="$WORKROOT/include"
rm -rf "$INCLUDE"
mkdir -p "$INCLUDE"
cp -a "$VULKAN_HEADERS/." "$INCLUDE/"
cp -a "$ROOT/distro/vulkan/include/vulkan/vulkan_r5.h" "$INCLUDE/vulkan/vulkan_r5.h"

# Jolt and the program are built with the same defines: Jolt checks at
# start that they match (RegisterTypes, JPH_VERSION_ID). No asserts, no
# profiler, no debug renderer, single precision. The CPU baseline is plain
# x86_64 (SSE2), so it runs on every AMD64 machine.
CXXFLAGS=(-std=c++17 -O2 -DNDEBUG -fPIC
	-fmacro-prefix-map="$WORKROOT/"= -fdebug-prefix-map="$WORKROOT/"=
	-fmacro-prefix-map="$ROOT/"= -fdebug-prefix-map="$ROOT/"=)

# --- Jolt, as a static library ---
mkdir -p "$OBJ/jolt" "$OBJ/app"
export CXX JOLT OBJ
export CXXFLAGS_LINE="${CXXFLAGS[*]}"
(cd "$JOLT" && find Jolt -name '*.cpp' | sort) | xargs -P"$(nproc)" -I{} sh -c '
	set -e
	object="$OBJ/jolt/$(echo "{}" | tr / _ | sed "s/\.cpp$/.o/")"
	$CXX $CXXFLAGS_LINE -I"$JOLT" -c "$JOLT/{}" -o "$object"
'
rm -f "$OBJ/libJolt.a"
"$AR" rcs "$OBJ/libJolt.a" "$OBJ"/jolt/*.o
echo "Jolt: $(ls "$OBJ"/jolt/*.o | wc -l) objects"

# --- the program ---
for source in WavePebble3D World Renderer Counter; do
	"$CXX" "${CXXFLAGS[@]}" -Wall -DVK_USE_PLATFORM_VIEW_RFIVE \
		-I"$INCLUDE" -I"$SYS/develop/headers" -I"$JOLT" \
		-I"$ROOT/distro/desktop/headers/private/interface" -I"$HERE" \
		-c "$HERE/$source.cpp" -o "$OBJ/app/$source.o"
done
BIN="$OBJ/WavePebble3D"
"$CXX" -o "$BIN" "$OBJ"/app/*.o "$OBJ/libJolt.a" \
	-L"$SYS/develop/lib" -lvulkan -lbe
"$STRIP" "$BIN"
"$RC" -o "$OBJ/WavePebble3D.rsrc" "$HERE/WavePebble3D.rdef"
"$XRES" -o "$BIN" "$OBJ/WavePebble3D.rsrc"

# --- checks on what was built ---
if strings "$BIN" | grep -E -q '/home/|/mnt/'; then
	echo "ERROR: a host path leaked into WavePebble3D" >&2
	exit 1
fi
needed="$("$READELF" -d "$BIN" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | sort | tr '\n' ' ')"
echo "WavePebble3D NEEDED: $needed"
for lib in $needed; do
	case "$lib" in
		libvulkan.so.1|libbe.so|libroot.so|libstdc++.so.6|libgcc_s.so.1) ;;
		*) echo "ERROR: unexpected NEEDED $lib (Jolt must be static)" >&2; exit 1 ;;
	esac
done

# --- package ---
rm -rf "$STAGE"
mkdir -p "$STAGE/demos" "$STAGE/data/deskbar/menu/Demos" \
	"$STAGE/documentation/packages/wavepebble3d"
cp -a "$BIN" "$STAGE/demos/WavePebble3D"
chmod 755 "$STAGE/demos/WavePebble3D"
# The signature becomes an attribute, as jam's MimeSet does.
"$MIMESET" -f --mimedb "$MIMEDB" "$STAGE/demos/WavePebble3D"
ln -sfn ../../../../demos/WavePebble3D "$STAGE/data/deskbar/menu/Demos/WavePebble 3D"
cp -f "$JOLT/LICENSE" "$STAGE/documentation/packages/wavepebble3d/JoltPhysics-LICENSE"
cat > "$STAGE/documentation/packages/wavepebble3d/SOURCE.txt" <<EOF
WavePebble 3D ${VER}, a demo of R5 Operating System. MIT, copyright 2026
R5 Operating System Contributors: distro/apps/pebble3d in
https://github.com/r5-operating-system/r5os. The stone (R5Pebble3D.h) is
R5 artwork, GPL-3.0-or-later.

It links Jolt Physics ${JOLT_VER} statically. MIT, Copyright 2021 Jorrit Rouwe
(JoltPhysics-LICENSE in this folder). Built from
${JOLT_URL}
  sha256 ${JOLT_SHA}
with distro/apps/pebble3d/jolt-haiku.patch (one line of Jolt/Core/Core.h).
Recipe: distro/apps/pebble3d/build-wavepebble3d.sh.
EOF
cat > "$STAGE/.PackageInfo" <<EOF
name			wavepebble3d
version			${VER}-${REV}
architecture		x86_64
summary			"Glass R5 pebbles to throw around, drawn with Vulkan"
description		"WavePebble 3D, a demo of R5 Operating System: the R5 wave pebble as a glass stone in 3D. Pebbles drift in a dark space and bounce off the window's edges. Drag one to throw it, click empty space to add one, R starts over. It draws as fast as the graphics allow and counts the frames in the corner. Physics by Jolt Physics."
packager		"R5OS <r5os@localhost>"
vendor			"R5OS"
copyrights {
	"2026 R5 Operating System Contributors"
	"2021 Jorrit Rouwe"
}
licenses {
	"MIT"
	"GNU GPL v3"
}
provides {
	wavepebble3d = ${VER}
}
requires {
	haiku
	vulkan_loader
}
EOF

rm -f "$OUT"
"$PKG" create -C "$STAGE" "$OUT"
sha256sum "$OUT"
echo "Built $OUT. Publish it (owner's OK first):"
echo "  scripts/publish-package.sh $OUT image"
