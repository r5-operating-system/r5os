#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Compiles the slow pipelines of an R5 boot with Mesa's ANV on Linux, in
# WSL, without Intel hardware (X1 boot 54, 14 Dec 2026). app_server writes
# every graphics pipeline that took 250 ms or more, with gpu_debug, to
# /boot/system/var/log/r5-gpu/pipelines/run-<n>/ (PipelineDump.cpp);
# scripts/read-stick-logs.py copies that folder to
# generated/boot-5625u-<n>/r5-gpu/. This script builds, once, Mesa
# 26.3.2 for Linux with ANV and the intel_noop drm-shim from the pinned
# tarball (the hash of distro/mesa/build-radv.sh) and the release flags of
# the R5 recipe (-Dbuildtype=release -Db_ndebug=true), and libdrm 2.4.134
# for Linux, then runs distro/mesa/replay/r5-pipeline-replay.c on the
# folder with the device id of the dump. ANV's own disk cache is off, so
# every pipeline is compiled cold, as on R5's first start.
#
# The Linux tree is a fresh copy of the tarball, apart from the Haiku
# build tree: R5's Mesa patches (distro/mesa/patches) change the DRM calls,
# the futex and the allocators for Haiku, none the Intel compiler
# (src/intel/compiler), so the compiler that runs here is the one R5 runs.
# What differs: the host gcc instead of the Haiku cross gcc 13.3, glibc's
# malloc instead of libroot's, and Linux's scheduler and clock.
#
# usage: scripts/anv-replay-wsl.sh <run folder>
#   for example generated/boot-5625u-55/r5-gpu/pipelines/run-1
# R5_ANV_REPLAY_WORK sets the work folder (default
# /home/nickr/r5os/mesa-build/linux-anv). The first run builds for some
# minutes; it does not take the build lock and does not touch the Haiku
# tree, the Haiku Mesa build or the shared r5-sysroot.
set -euo pipefail

if [ $# -ne 1 ] || [ ! -f "$1/device.txt" ]; then
	echo "usage: $0 <run folder with device.txt and pipeline-*.txt>" >&2
	exit 2
fi
RUN=$(realpath "$1")
ROOT=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)

MESA_VERSION=26.3.2
MESA_SHA256=a517285df253e605b5f5cb3ed600c2b2d44540e32ce46aa118d244bec89b103d
LIBDRM_VERSION=2.4.134
LIBDRM_SHA256=ac5e74d157830eb8bee44c6a6bf3ad49774ef0dd2a72bdad74a8f20308b52a95
BUILD=/home/nickr/r5os/mesa-build
WORK=${R5_ANV_REPLAY_WORK:-$BUILD/linux-anv}
CLC=$BUILD/clc-$MESA_VERSION
MESON="python3 $BUILD/meson-1.7.0/meson.py"
# ninja is in $BUILD; mesa_clc and vtn_bindgen2 (Linux programs) in $CLC/bin
export PATH=$CLC/bin:$BUILD:/usr/bin:/bin
if [ ! -x "$CLC/bin/mesa_clc" ] || [ ! -x "$CLC/bin/vtn_bindgen2" ]; then
	echo "no mesa_clc $MESA_VERSION for Linux: run distro/mesa/build-mesa-clc.sh" >&2
	exit 1
fi
mkdir -p "$WORK"

fetch() {
	local url=$1 file=$2 sum=$3
	if [ ! -f "$file" ]; then
		curl -fsSL --retry 3 -o "$file.tmp" "$url"
		mv "$file.tmp" "$file"
	fi
	echo "$sum  $file" | sha256sum -c - >/dev/null
}

# libdrm for Linux, only the core library: ANV and the drm-shim need its
# headers and drmGetDevices2().
DRM_PREFIX=$WORK/libdrm-install
if [ ! -f "$DRM_PREFIX/lib/pkgconfig/libdrm.pc" ]; then
	tarball=/home/nickr/r5os/src-third/libdrm-$LIBDRM_VERSION.tar.xz
	[ -f "$tarball" ] || tarball=$WORK/libdrm-$LIBDRM_VERSION.tar.xz
	fetch "https://dri.freedesktop.org/libdrm/libdrm-$LIBDRM_VERSION.tar.xz" \
		"$tarball" "$LIBDRM_SHA256"
	rm -rf "$WORK/libdrm-$LIBDRM_VERSION" "$WORK/libdrm-build"
	tar -xf "$tarball" -C "$WORK"
	$MESON setup "$WORK/libdrm-build" "$WORK/libdrm-$LIBDRM_VERSION" \
		--prefix="$DRM_PREFIX" --libdir=lib -Dbuildtype=release \
		-Dintel=disabled -Damdgpu=disabled -Dradeon=disabled \
		-Dnouveau=disabled -Dvmwgfx=disabled -Domap=disabled \
		-Dexynos=disabled -Dfreedreno=disabled -Dtegra=disabled \
		-Dvc4=disabled -Detnaviv=disabled -Dcairo-tests=disabled \
		-Dman-pages=disabled -Dvalgrind=disabled -Dtests=false -Dudev=false
	ninja -C "$WORK/libdrm-build" install
fi
export PKG_CONFIG_PATH=$DRM_PREFIX/lib/pkgconfig

# Mesa for Linux: ANV, the intel_noop drm-shim, no OpenGL, no LLVM.
SRC=$WORK/mesa-$MESA_VERSION
MESA_BUILD=$WORK/mesa-build
DRIVER=$MESA_BUILD/src/intel/vulkan/libvulkan_intel.so
SHIM=$MESA_BUILD/src/intel/tools/libintel_noop_drm_shim.so
if [ ! -f "$DRIVER" ] || [ ! -f "$SHIM" ]; then
	if [ ! -d "$SRC" ]; then
		fetch "https://archive.mesa3d.org/mesa-$MESA_VERSION.tar.xz" \
			"$BUILD/mesa-$MESA_VERSION.tar.xz" "$MESA_SHA256"
		tar -xf "$BUILD/mesa-$MESA_VERSION.tar.xz" -C "$WORK"
	fi
	if [ ! -f "$MESA_BUILD/build.ninja" ]; then
		$MESON setup "$MESA_BUILD" "$SRC" \
			-Dbuildtype=release -Db_ndebug=true \
			-Dplatforms= -Dgallium-drivers= -Dvulkan-drivers=intel \
			-Dtools=drm-shim -Dmesa-clc=system -Dllvm=disabled \
			-Dopengl=false -Degl=disabled -Dglx=disabled -Dgbm=disabled \
			-Dgles1=disabled -Dgles2=disabled -Dvideo-codecs= \
			-Dvalgrind=disabled -Dlibunwind=disabled -Dlmsensors=disabled \
			-Dxmlconfig=disabled -Dexpat=disabled -Dintel-rt=disabled \
			-Dspirv-tools=disabled -Dbuild-tests=false
	fi
	ninja -C "$MESA_BUILD" src/intel/vulkan/libvulkan_intel.so \
		src/intel/tools/libintel_noop_drm_shim.so
fi

# The replay program, against the same tree's Vulkan headers.
REPLAY=$WORK/r5-pipeline-replay
if [ ! -x "$REPLAY" ] \
		|| [ "$ROOT/distro/mesa/replay/r5-pipeline-replay.c" -nt "$REPLAY" ]; then
	gcc -std=gnu11 -O2 -Wall -I"$SRC/include" \
		"$ROOT/distro/mesa/replay/r5-pipeline-replay.c" -o "$REPLAY" -ldl
fi

# The device of the dump: "device <vendor> <device> <driver> <api>".
device=$(awk '$1 == "device" { print $3; exit }' "$RUN/device.txt")
if [ -z "$device" ]; then
	echo "no device line in $RUN/device.txt" >&2
	exit 1
fi
echo "replay of $RUN on ANV $MESA_VERSION (drm-shim, device $device)"
env LD_PRELOAD="$SHIM" INTEL_STUB_GPU_DEVICE_ID="$device" \
	LD_LIBRARY_PATH="$DRM_PREFIX/lib" MESA_SHADER_CACHE_DISABLE=true \
	"$REPLAY" "$DRIVER" "$RUN"
