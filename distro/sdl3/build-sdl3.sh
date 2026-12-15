#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
#
# Cross-build SDL3 3.4.22 for R5 with VK_RFIVE_view_surface Vulkan support
# and pack libsdl3 + libsdl3_devel (x86_64).
set -eu

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
HAIKU=/home/nickr/r5os/haiku
MESAROOT=/home/nickr/r5os/mesa-build
SRCROOT=/home/nickr/r5os/sdl-build
VER=3.4.22
REV=2
LIBVER=0.4.22
TARBALL="$SRCROOT/SDL3-${VER}.tar.gz"
URL="https://github.com/libsdl-org/SDL/releases/download/release-${VER}/SDL3-${VER}.tar.gz"
SHA=60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427
PRISTINE="$SRCROOT/SDL3-${VER}"
WORK="$SRCROOT/sdl3-r5"
INSTALL_PREFIX="$SRCROOT/sdl3-install"
STAGE_RT="$SRCROOT/libsdl3-pkg"
STAGE_DEV="$SRCROOT/libsdl3_devel-pkg"
OUT_RT="$ROOT/distro/packages/x86_64/libsdl3-${VER}-${REV}-x86_64.hpkg"
OUT_DEV="$ROOT/distro/packages/x86_64/libsdl3_devel-${VER}-${REV}-x86_64.hpkg"

CXX_BIN="$HAIKU/generated.x86_64/cross-tools-x86_64/bin"
SYSROOT="$HAIKU/generated.x86_64/cross-tools-x86_64/sysroot"
MESA_SYS="$MESAROOT/sysroot"
HDR_PREFIX="$MESAROOT/vulkan-headers-r5/install/include"
REL="$HAIKU/generated.x86_64/objects/haiku/x86_64/release"
PKG="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package/package"

CMAKE_HOST="$MESAROOT/cmake-3.31.8-linux-x86_64/bin/cmake"
if [[ ! -x "$CMAKE_HOST" ]]; then
	echo "ERROR: missing $CMAKE_HOST (run distro/vulkan/build-loader.sh first)" >&2
	exit 1
fi
export PATH="$MESAROOT/cmake-3.31.8-linux-x86_64/bin:$MESAROOT:$PATH"

mkdir -p "$SRCROOT"
if [[ ! -f "$TARBALL" ]]; then
	if [[ -f "/home/nickr/r5os/sdl-research/SDL3-${VER}.tar.gz" ]]; then
		cp -f "/home/nickr/r5os/sdl-research/SDL3-${VER}.tar.gz" "$TARBALL"
	else
		curl -fsSL -o "$TARBALL" "$URL"
	fi
fi
echo "$SHA  $TARBALL" | sha256sum -c -

if [[ ! -f "$PRISTINE/CMakeLists.txt" ]]; then
	tar -xzf "$TARBALL" -C "$SRCROOT"
fi

rm -rf "$WORK" "$INSTALL_PREFIX"
cp -a "$PRISTINE" "$WORK"

patch -p1 --forward --batch -d "$WORK" < "$ROOT/distro/sdl3/patches/haiku-bmodes-free.patch"
patch -p1 --forward --batch -d "$WORK" < "$ROOT/distro/sdl3/patches/r5-view-surface-vulkan.patch"
# SDL_DisableScreenSaver() holds the screen on (docs/design/KEEP-SCREEN-ON.md)
patch -p1 --forward --batch -d "$WORK" < "$ROOT/distro/sdl3/patches/r5-screensaver.patch"
cp -a "$ROOT/distro/sdl3/src/video/haiku/SDL_bvulkan.h" "$WORK/src/video/haiku/SDL_bvulkan.h"
cp -a "$ROOT/distro/sdl3/src/video/haiku/SDL_bvulkan.cc" "$WORK/src/video/haiku/SDL_bvulkan.cc"
cp -a "$ROOT/distro/sdl3/src/video/haiku/SDL_bscreensaver.h" "$WORK/src/video/haiku/SDL_bscreensaver.h"
cp -a "$ROOT/distro/sdl3/src/video/haiku/SDL_bscreensaver.cc" "$WORK/src/video/haiku/SDL_bscreensaver.cc"

cp -a "$ROOT/distro/vulkan/include/vulkan/vulkan_r5.h" "$HDR_PREFIX/vulkan/vulkan_r5.h"

# Include Haiku cross-sysroot, Mesa sysroot (libGL), and R5 vulkan_r5.h.
cat > "$WORK/haiku-toolchain.cmake" <<EOF
set(CMAKE_SYSTEM_NAME Haiku)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER $CXX_BIN/x86_64-unknown-haiku-gcc)
set(CMAKE_CXX_COMPILER $CXX_BIN/x86_64-unknown-haiku-g++)
set(CMAKE_SYSROOT $SYSROOT)
set(CMAKE_FIND_ROOT_PATH $SYSROOT $MESA_SYS)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE BOTH)
set(CMAKE_C_FLAGS_INIT "-I$HDR_PREFIX -I$MESA_SYS/include -I$MESA_SYS/include/opengl -fmacro-prefix-map=$WORK/= -fmacro-prefix-map=$ROOT/=")
set(CMAKE_CXX_FLAGS_INIT "-I$HDR_PREFIX -I$MESA_SYS/include -I$MESA_SYS/include/opengl -fmacro-prefix-map=$WORK/= -fmacro-prefix-map=$ROOT/=")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-L$MESA_SYS/lib -L$REL/kits -L$REL/kits/media -L$REL/kits/game -L$REL/kits/device -L$REL/kits/textencoding -L$REL/kits/tracker -L$REL/system/libroot")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-L$MESA_SYS/lib -L$REL/kits -L$REL/kits/media -L$REL/kits/game -L$REL/kits/device -L$REL/kits/textencoding -L$REL/kits/tracker -L$REL/system/libroot")
EOF

cmake -S "$WORK" -B "$WORK/build" \
	-DCMAKE_TOOLCHAIN_FILE="$WORK/haiku-toolchain.cmake" \
	-DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_INSTALL_PREFIX=/boot/system \
	-DCMAKE_INSTALL_INCLUDEDIR=develop/headers \
	-DCMAKE_INSTALL_LIBDIR=lib \
	-DCMAKE_INSTALL_DATADIR=data \
	-DSDL_STATIC=OFF \
	-DSDL_RPATH=OFF \
	-DSDL_VULKAN=ON \
	-DSDL_TESTS=ON \
	-DSDL_TEST_LIBRARY=ON \
	-G Ninja

ninja -C "$WORK/build"
DESTDIR="$INSTALL_PREFIX" ninja -C "$WORK/build" install

# Keep test binaries handy for QEMU verification (not installed in package).
mkdir -p "$SRCROOT/tests-sdl3"
for t in testvulkan testsprite; do
	if [[ -f "$WORK/build/test/$t" ]]; then
		cp -f "$WORK/build/test/$t" "$SRCROOT/tests-sdl3/$t"
		"$CXX_BIN/x86_64-unknown-haiku-strip" --strip-unneeded "$SRCROOT/tests-sdl3/$t"
	fi
done

# Verify no host build paths leaked into the shared library.
LIBSO="$INSTALL_PREFIX/boot/system/lib/libSDL3.so.${LIBVER}"
if [[ ! -f "$LIBSO" ]]; then
	echo "ERROR: expected $LIBSO" >&2
	ls -la "$INSTALL_PREFIX/boot/system/lib/" >&2
	exit 1
fi
"$CXX_BIN/x86_64-unknown-haiku-strip" --strip-unneeded "$LIBSO"
if strings "$LIBSO" | grep -q '/home/nickr'; then
	echo "ERROR: host build path leaked into $LIBSO" >&2
	exit 1
fi

# --- Runtime package: libsdl3 ---
rm -rf "$STAGE_RT"
mkdir -p "$STAGE_RT/lib"
cp -a "$LIBSO" "$STAGE_RT/lib/"
cp -a "$INSTALL_PREFIX/boot/system/lib/libSDL3.so.0" "$STAGE_RT/lib/"

cat > "$STAGE_RT/.PackageInfo" <<EOF
name			libsdl3
version			${VER}-${REV}
architecture		x86_64
summary			"Simple Direct Media Layer 3.0 (R5 with Vulkan)"
description		"Simple DirectMedia Layer 3 (${VER}), built by R5 with VK_RFIVE_view_surface Vulkan support on Haiku BView."
packager		"R5OS <r5os@localhost>"
vendor			"R5OS"
copyrights {
	"1997-2026 Sam Lantinga"
	"2026 R5OS Contributors"
}
licenses {
	"Zlib"
	"MIT"
}
provides {
	libsdl3 = ${VER} compat >= 3.0
	lib:libSDL3 = ${LIBVER} compat >= 0
}
requires {
	haiku
	lib:libGL
}
EOF

# --- Devel package: libsdl3_devel ---
rm -rf "$STAGE_DEV"
mkdir -p "$STAGE_DEV/develop/headers" "$STAGE_DEV/develop/lib/pkgconfig" "$STAGE_DEV/lib/cmake"
cp -a "$INSTALL_PREFIX/boot/system/develop/headers/SDL3" "$STAGE_DEV/develop/headers/"
cp -a "$INSTALL_PREFIX/boot/system/lib/libSDL3_test.a" "$STAGE_DEV/develop/lib/"
ln -sf ../../lib/libSDL3.so.${LIBVER} "$STAGE_DEV/develop/lib/libSDL3.so"
ln -sf ../../lib/libSDL3.so.${LIBVER} "$STAGE_DEV/develop/lib/libSDL3.so.0"
cp -a "$INSTALL_PREFIX/boot/system/lib/pkgconfig/sdl3.pc" "$STAGE_DEV/develop/lib/pkgconfig/"
cp -a "$INSTALL_PREFIX/boot/system/lib/cmake/SDL3" "$STAGE_DEV/lib/cmake/"

# Fix pkg-config and cmake paths to match Haiku layout (/boot/system/develop/lib).
sed -i 's|^libdir=.*|libdir=${prefix}/develop/lib|' "$STAGE_DEV/develop/lib/pkgconfig/sdl3.pc"
sed -i 's|^includedir=.*|includedir=${prefix}/develop/headers|' "$STAGE_DEV/develop/lib/pkgconfig/sdl3.pc"
sed -i 's,${_IMPORT_PREFIX}/lib/libSDL3_test\.a,${_IMPORT_PREFIX}/develop/lib/libSDL3_test.a,g' \
	"$STAGE_DEV/lib/cmake/SDL3/SDL3testTargets-release.cmake"

if grep -rn '/home/nickr' "$STAGE_DEV/develop/lib/pkgconfig" "$STAGE_DEV/lib/cmake"; then
	echo "ERROR: host build path leaked into libsdl3_devel metadata" >&2
	exit 1
fi

cat > "$STAGE_DEV/.PackageInfo" <<EOF
name			libsdl3_devel
version			${VER}-${REV}
architecture		x86_64
summary			"Simple Direct Media Layer 3.0 (development files)"
description		"Development headers, CMake config, pkg-config, and test library for R5 SDL3 ${VER}."
packager		"R5OS <r5os@localhost>"
vendor			"R5OS"
copyrights {
	"1997-2026 Sam Lantinga"
	"2026 R5OS Contributors"
}
licenses {
	"Zlib"
	"MIT"
}
provides {
	libsdl3_devel = ${VER} compat >= 3.0
	devel:libSDL3 = ${LIBVER} compat >= 0
	devel:libSDL3_test = ${VER}
}
requires {
	libsdl3 == ${VER} base
}
EOF

mkdir -p "$(dirname "$OUT_RT")"
rm -f "$OUT_RT" "$OUT_DEV"
"$PKG" create -C "$STAGE_RT" "$OUT_RT"
"$PKG" create -C "$STAGE_DEV" "$OUT_DEV"
echo "created $OUT_RT"
echo "created $OUT_DEV"
sha256sum "$OUT_RT" "$OUT_DEV"
