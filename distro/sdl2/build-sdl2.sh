#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
#
# Cross-build sdl2-compat 2.32.74 for R5 (translating SDL2 API calls to R5's
# Vulkan-enabled SDL3) and pack libsdl2 + libsdl2_devel (x86_64).
set -eu

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
HAIKU=/home/nickr/r5os/haiku
MESAROOT=/home/nickr/r5os/mesa-build
SRCROOT=/home/nickr/r5os/sdl-build
VER=2.32.74
REV=1
LIBVER=0.3200.74
TARBALL="$SRCROOT/sdl2-compat-${VER}.tar.gz"
URL="https://github.com/libsdl-org/sdl2-compat/releases/download/release-${VER}/sdl2-compat-${VER}.tar.gz"
SHA=ec68abde77e2e459c8abc4f9587b8976b5d2a657b2bfda2fb3a079b0f8924588
PRISTINE="$SRCROOT/sdl2-compat-${VER}"
WORK="$SRCROOT/sdl2-compat-r5"
SDL3_INSTALL="$SRCROOT/sdl3-install"
INSTALL_PREFIX="$SRCROOT/sdl2-install"
STAGE_RT="$SRCROOT/libsdl2-pkg"
STAGE_DEV="$SRCROOT/libsdl2_devel-pkg"
OUT_RT="$ROOT/distro/packages/x86_64/libsdl2-${VER}-${REV}-x86_64.hpkg"
OUT_DEV="$ROOT/distro/packages/x86_64/libsdl2_devel-${VER}-${REV}-x86_64.hpkg"

CXX_BIN="$HAIKU/generated.x86_64/cross-tools-x86_64/bin"
SYSROOT="$HAIKU/generated.x86_64/cross-tools-x86_64/sysroot"
MESA_SYS="$MESAROOT/sysroot"
REL="$HAIKU/generated.x86_64/objects/haiku/x86_64/release"
PKG="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package/package"

CMAKE_HOST="$MESAROOT/cmake-3.31.8-linux-x86_64/bin/cmake"
if [[ ! -x "$CMAKE_HOST" ]]; then
	echo "ERROR: missing $CMAKE_HOST" >&2
	exit 1
fi
if [[ ! -d "$SDL3_INSTALL/boot/system/develop/headers/SDL3" ]]; then
	echo "ERROR: missing SDL3 headers in $SDL3_INSTALL (run distro/sdl3/build-sdl3.sh first)" >&2
	exit 1
fi
export PATH="$MESAROOT/cmake-3.31.8-linux-x86_64/bin:$MESAROOT:$PATH"

mkdir -p "$SRCROOT"
if [[ ! -f "$TARBALL" ]]; then
	if [[ -f "/home/nickr/r5os/sdl-research/sdl2-compat-${VER}.tar.gz" ]]; then
		cp -f "/home/nickr/r5os/sdl-research/sdl2-compat-${VER}.tar.gz" "$TARBALL"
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

patch -p1 --forward --batch -d "$WORK" < "$ROOT/distro/sdl2/patches/haiku-support.patch"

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
set(CMAKE_C_FLAGS_INIT "-I$SDL3_INSTALL/boot/system/develop/headers -I$MESA_SYS/include -fmacro-prefix-map=$WORK/= -fmacro-prefix-map=$ROOT/=")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-L$MESA_SYS/lib -L$REL/system/libroot")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-L$MESA_SYS/lib -L$REL/system/libroot")
EOF

cmake -S "$WORK" -B "$WORK/build" \
	-DCMAKE_TOOLCHAIN_FILE="$WORK/haiku-toolchain.cmake" \
	-DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_INSTALL_PREFIX=/boot/system \
	-DCMAKE_INSTALL_INCLUDEDIR=develop/headers \
	-DCMAKE_INSTALL_LIBDIR=lib \
	-DCMAKE_INSTALL_BINDIR=bin \
	-DCMAKE_INSTALL_DATAROOTDIR=data \
	-DSDL3_INCLUDE_DIRS="$SDL3_INSTALL/boot/system/develop/headers" \
	-DSDL2COMPAT_X11=OFF \
	-DSDL2COMPAT_TESTS=ON \
	-DSDL2COMPAT_STATIC=OFF \
	-G Ninja

ninja -C "$WORK/build"
DESTDIR="$INSTALL_PREFIX" ninja -C "$WORK/build" install

# Keep SDL2 test binaries handy for QEMU verification (not installed in package).
mkdir -p "$SRCROOT/tests-sdl2"
for t in testvulkan testsprite2; do
	if [[ -f "$WORK/build/test/$t" ]]; then
		cp -f "$WORK/build/test/$t" "$SRCROOT/tests-sdl2/$t"
		"$CXX_BIN/x86_64-unknown-haiku-strip" --strip-unneeded "$SRCROOT/tests-sdl2/$t"
	fi
done

LIBSO="$INSTALL_PREFIX/boot/system/lib/libSDL2-2.0.so.${LIBVER}"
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

# --- Runtime package: libsdl2 ---
rm -rf "$STAGE_RT"
mkdir -p "$STAGE_RT/lib"
cp -a "$LIBSO" "$STAGE_RT/lib/"
cp -a "$INSTALL_PREFIX/boot/system/lib/libSDL2-2.0.so.0" "$STAGE_RT/lib/"

cat > "$STAGE_RT/.PackageInfo" <<EOF
name			libsdl2
version			${VER}-${REV}
architecture		x86_64
summary			"Simple Direct Media Layer 2.0 (sdl2-compat on R5 SDL3)"
description		"SDL2 compatibility library (sdl2-compat ${VER}) built by R5 on top of R5's Vulkan-enabled SDL3, replacing classic libsdl2 transparently."
packager		"R5OS <r5os@localhost>"
vendor			"R5OS"
copyrights {
	"1997-2026 Sam Lantinga"
	"2026 R5OS Contributors"
}
licenses {
	"Zlib"
}
provides {
	libsdl2 = ${VER} compat >= 2.0
	lib:libSDL2_2.0 = ${LIBVER} compat >= 0
}
requires {
	haiku
	lib:libSDL3 >= 0.4.22
}
EOF

# --- Devel package: libsdl2_devel ---
rm -rf "$STAGE_DEV"
mkdir -p "$STAGE_DEV/bin" "$STAGE_DEV/develop/headers" "$STAGE_DEV/develop/lib/pkgconfig" "$STAGE_DEV/lib/cmake" "$STAGE_DEV/data/aclocal"
cp -a "$INSTALL_PREFIX/boot/system/bin/sdl2-config" "$STAGE_DEV/bin/"
cp -a "$INSTALL_PREFIX/boot/system/develop/headers/SDL2" "$STAGE_DEV/develop/headers/"
cp -a "$INSTALL_PREFIX/boot/system/lib/libSDL2main.a" "$STAGE_DEV/develop/lib/"
ln -sf ../../lib/libSDL2-2.0.so.${LIBVER} "$STAGE_DEV/develop/lib/libSDL2.so"
ln -sf ../../lib/libSDL2-2.0.so.${LIBVER} "$STAGE_DEV/develop/lib/libSDL2-2.0.so"
ln -sf ../../lib/libSDL2-2.0.so.${LIBVER} "$STAGE_DEV/develop/lib/libSDL2-2.0.so.0"
cp -a "$INSTALL_PREFIX/boot/system/lib/pkgconfig/sdl2-compat.pc" "$STAGE_DEV/develop/lib/pkgconfig/sdl2.pc"
cp -a "$INSTALL_PREFIX/boot/system/lib/cmake/SDL2" "$STAGE_DEV/lib/cmake/"
cp -a "$INSTALL_PREFIX/boot/system/data/aclocal/sdl2.m4" "$STAGE_DEV/data/aclocal/"

# Fix pkg-config, sdl2-config, and cmake paths to match Haiku layout.
sed -i 's|^libdir=.*|libdir=${prefix}/develop/lib|' "$STAGE_DEV/develop/lib/pkgconfig/sdl2.pc"
sed -i 's|^includedir=.*|includedir=${prefix}/develop/headers|' "$STAGE_DEV/develop/lib/pkgconfig/sdl2.pc"
sed -i 's|^libdir=.*|libdir=${exec_prefix}/develop/lib|' "$STAGE_DEV/bin/sdl2-config"
sed -i 's|^includedir=.*|includedir=${prefix}/develop/headers|' "$STAGE_DEV/bin/sdl2-config"
if [[ -f "$STAGE_DEV/lib/cmake/SDL2/SDL2mainTargets-release.cmake" ]]; then
	sed -i 's,${_IMPORT_PREFIX}/lib/libSDL2main\.a,${_IMPORT_PREFIX}/develop/lib/libSDL2main.a,g' \
		"$STAGE_DEV/lib/cmake/SDL2/SDL2mainTargets-release.cmake"
fi

if grep -rn '/home/nickr' "$STAGE_DEV/develop/lib/pkgconfig" "$STAGE_DEV/lib/cmake" "$STAGE_DEV/bin/sdl2-config"; then
	echo "ERROR: host build path leaked into libsdl2_devel metadata" >&2
	exit 1
fi

cat > "$STAGE_DEV/.PackageInfo" <<EOF
name			libsdl2_devel
version			${VER}-${REV}
architecture		x86_64
summary			"Simple Direct Media Layer 2.0 (development files)"
description		"Development headers, sdl2-config, CMake config, and pkg-config for R5 sdl2-compat ${VER}."
packager		"R5OS <r5os@localhost>"
vendor			"R5OS"
copyrights {
	"1997-2026 Sam Lantinga"
	"2026 R5OS Contributors"
}
licenses {
	"Zlib"
}
provides {
	libsdl2_devel = ${VER} compat >= 2.0
	cmd:sdl2_config = ${VER} compat >= 2.0
	devel:libSDL2 = ${LIBVER} compat >= 0
	devel:libSDL2_2.0 = ${LIBVER} compat >= 0
	devel:libSDL2main = ${VER}
}
requires {
	libsdl2 == ${VER} base
}
EOF

mkdir -p "$(dirname "$OUT_RT")"
rm -f "$OUT_RT" "$OUT_DEV"
"$PKG" create -C "$STAGE_RT" "$OUT_RT"
"$PKG" create -C "$STAGE_DEV" "$OUT_DEV"
echo "created $OUT_RT"
echo "created $OUT_DEV"
sha256sum "$OUT_RT" "$OUT_DEV"
