#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Cross build of the R5 libdrm 2.4.134 (the R5 DRM library, #5248) into
# /home/nickr/r5os/r5-sysroot (R5_SYSROOT), where build-radv.sh and
# scripts/build-gpu-packages.py take it. Run it before build-radv.sh whenever
# distro/graphics/libdrm-r5 or the R5 GPU interface header changed.
#
#   sh distro/mesa/build-libdrm.sh
#
# Every run starts from the pinned tarball: a fresh tree, haiku.py (the R5
# files and patches), meson with the options of the libdrm-2.4.134-2 build of
# 13 Dec 2026 plus a release build type (-O2, NDEBUG; libdrm -3, GPU
# performance audit round 1, finding D1: without it meson's default is a
# debug build at -O0 with asserts), ninja install. It then checks that the library has the Intel
# front end (I3a). Takes the same build lock as build-radv.sh, unless
# R5_BUILD_LOCK=none (an own folder; the paths: r5-build-paths.sh).
set -e
ROOT=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
LIBDRM_VERSION=2.4.134
LIBDRM_SHA256=ac5e74d157830eb8bee44c6a6bf3ad49774ef0dd2a72bdad74a8f20308b52a95
. "$ROOT/distro/mesa/r5-build-paths.sh"
SRC_DIR=$R5_SRC_THIRD
SRC=$SRC_DIR/libdrm-$LIBDRM_VERSION
SYSROOT=$R5_SYSROOT
MESON="python3 $R5_MESA_TOOLS/meson-1.7.0/meson.py"
export PATH=$R5_MESA_TOOLS:$R5_MESA_TOOLS/bin:/usr/bin:/bin

if [ "${R5_BUILD_LOCK:-}" != none ] && [ "${R5_BUILD_LOCK_HELD:-}" != 1 ]; then
	R5_BUILD_LOCK_FILE=${R5_BUILD_LOCK_FILE:-/home/nickr/r5os/.r5-build.lock}
	exec 9>>"$R5_BUILD_LOCK_FILE"
	if ! flock -n 9; then
		echo "build-libdrm: the WSL Haiku tree is busy:" \
			"$(cat "$R5_BUILD_LOCK_FILE.who" 2>/dev/null || echo unknown)" >&2
		echo "build-libdrm: waiting (at most ${R5_BUILD_LOCK_WAIT:-7200} s)" >&2
		if ! flock -w "${R5_BUILD_LOCK_WAIT:-7200}" 9; then
			echo "build-libdrm: still busy, giving up" >&2
			exit 1
		fi
	fi
	printf '%s pid %s, %s, since %s\n' "build-libdrm.sh" "$$" "$(pwd)" \
		"$(date '+%H:%M:%S')" > "$R5_BUILD_LOCK_FILE.who"
	export R5_BUILD_LOCK_FILE R5_BUILD_LOCK_HELD=1
	echo "build-lock: taken by build-libdrm.sh" >&2
fi

# The pinned source. A wrong hash stops here.
mkdir -p "$SRC_DIR"
tarball=$SRC_DIR/libdrm-$LIBDRM_VERSION.tar.xz
if [ ! -f "$tarball" ]; then
	curl -fsSL --retry 3 -o "$tarball.tmp" \
		"https://dri.freedesktop.org/libdrm/libdrm-$LIBDRM_VERSION.tar.xz"
	mv "$tarball.tmp" "$tarball"
fi
echo "$LIBDRM_SHA256  $tarball" | sha256sum -c -

# A fresh tree every time, so a changed patch or R5 file is never applied on
# top of an older one.
rm -rf "$SRC_DIR/libdrm-$LIBDRM_VERSION"
tar -xf "$tarball" -C "$SRC_DIR"
python3 "$ROOT/distro/graphics/libdrm-r5/haiku.py" "$SRC"
r5_machine_file "$ROOT/distro/mesa/haiku-cross.txt" "$SRC/haiku-cross.txt"
# The cross file forces r5/haiku_ioc.h; it and sys/sysmacros.h come from
# distro/mesa/compat (COMPAT.md), so a new R5_SYSROOT has them too.
mkdir -p "$SYSROOT/include"
cp -R "$ROOT/distro/mesa/compat/include/." "$SYSROOT/include/"

cd "$SRC"
$MESON setup build-r5 \
	--cross-file="$SRC/haiku-cross.txt" \
	-Damdgpu=enabled -Dintel=disabled -Dradeon=disabled -Dnouveau=disabled \
	-Dvmwgfx=disabled -Dtests=false -Dman-pages=disabled -Dvalgrind=disabled \
	-Dcairo-tests=disabled -Dbuildtype=release -Db_ndebug=true \
	-Dprefix="$SYSROOT" -Dlibdir=lib
ninja -C build-r5 install

# The Intel front end (r5_translate_i915.c) must be in the library.
lib=$SYSROOT/lib/libdrm.so.2.${LIBDRM_VERSION##*.}.0
count=$(strings "$lib" | grep -c i915 || true)
if [ "$count" -eq 0 ]; then
	echo "build-libdrm: $lib has no i915 strings: no Intel front end" >&2
	exit 1
fi
if ! strings "$lib" | grep -q DRM_IOCTL_XE_VM_BIND; then
	echo "build-libdrm: $lib has no front end for Intel's driver xe" >&2
	exit 1
fi
# The render node rule for every vendor: the call, and the header Mesa's
# WSI and EGL include (docs/GPU-ARCHITECTURE.md, "Finding the render node").
if ! strings "$lib" | grep -qx r5_drm_render_node \
	|| [ ! -f "$SYSROOT/include/r5/r5_gpu_node.h" ]; then
	echo "build-libdrm: no r5_drm_render_node or r5/r5_gpu_node.h" >&2
	exit 1
fi
echo "build-libdrm: ok, $lib ($count i915 strings)"
