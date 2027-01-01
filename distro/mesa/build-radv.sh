#!/bin/sh
# Cross build of Mesa 26.3.2 with RADV and Zink (#5248).
# Mesa 26.3.2: https://archive.mesa3d.org/mesa-26.3.2.tar.xz, sha256
# a517285df253e605b5f5cb3ed600c2b2d44540e32ce46aa118d244bec89b103d.
# libdrm 2.4.134 (Mesa 26 needs 2.4.133 or newer) is built with
# distro/mesa/build-libdrm.sh (distro/graphics/libdrm-r5/haiku.py) and installed in
# ~/r5os/r5-sysroot first (sha256
# ac5e74d157830eb8bee44c6a6bf3ad49774ef0dd2a72bdad74a8f20308b52a95).
# LLVM 23 comes from distro/mesa/setup-llvm.sh, which also installs the
# llvm-config wrapper. Mesa 25.3.6 does not build against LLVM 22 or newer.
# sudo apt is not available here. mako 1.3.10 is unpacked into
# ~/.local/lib/python3.14/site-packages from the Ubuntu python3-mako deb.
# Lavapipe is built with VK_USE_PLATFORM_VIEW_RFIVE against R5's vk_icd.h.
# ANV (Intel, #5262, step I3b of docs/design/INTEL-GPU-PLAN.md) is built
# next to RADV. Its OpenCL C shaders need mesa_clc and vtn_bindgen2 for
# Linux: run distro/mesa/build-mesa-clc.sh once first (-Dmesa-clc=system).
set -e
ROOT=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
MESA_VERSION=26.3.2
MESA_SHA256=a517285df253e605b5f5cb3ed600c2b2d44540e32ce46aa118d244bec89b103d
MESA=$HOME/r5os/mesa-build/mesa-$MESA_VERSION
export PATH=$HOME/r5os/mesa-build:$HOME/r5os/mesa-build/bin:/usr/bin:/bin

# The cross compiler's sysroot is links into jam's packaging folder of the
# shared Haiku tree (hpkg_-haiku_devel.hpkg/contents). A jam that repacks
# haiku_devel removes and remakes those headers, and a configure test or a
# compile in that moment finds no limits.h (12 Dec 2026: "library 'dl' not
# found" in a fresh setup during a stick build). So this build takes the
# same lock as scripts/build-lock.sh, which needs bash; this is sh.
if [ "${R5_BUILD_LOCK_HELD:-}" != 1 ]; then
	R5_BUILD_LOCK_FILE=${R5_BUILD_LOCK_FILE:-$HOME/r5os/.r5-build.lock}
	exec 9>>"$R5_BUILD_LOCK_FILE"
	if ! flock -n 9; then
		echo "build-radv: the WSL Haiku tree is busy:" \
			"$(cat "$R5_BUILD_LOCK_FILE.who" 2>/dev/null || echo unknown)" >&2
		echo "build-radv: waiting (at most ${R5_BUILD_LOCK_WAIT:-7200} s)" >&2
		if ! flock -w "${R5_BUILD_LOCK_WAIT:-7200}" 9; then
			echo "build-radv: still busy, giving up" >&2
			exit 1
		fi
	fi
	printf '%s pid %s, %s, since %s\n' "build-radv.sh" "$$" "$(pwd)" \
		"$(date '+%H:%M:%S')" > "$R5_BUILD_LOCK_FILE.who"
	export R5_BUILD_LOCK_FILE R5_BUILD_LOCK_HELD=1
	echo "build-lock: taken by build-radv.sh" >&2
fi
SYSROOT_HEADERS=$HOME/r5os/haiku/generated.x86_64/cross-tools-x86_64/sysroot/boot/system/develop/headers
if [ ! -f "$SYSROOT_HEADERS/posix/limits.h" ] || [ ! -f "$SYSROOT_HEADERS/posix/dlfcn.h" ] \
	|| [ ! -f "$SYSROOT_HEADERS/os/kernel/R5Futex.h" ]; then
	echo "build-radv: the Haiku headers are not in the cross sysroot" \
		"($SYSROOT_HEADERS); build the Haiku tree first" >&2
	exit 1
fi

# The pinned source. A wrong hash stops here.
# The patches below take their files from it on every run.
tarball=$HOME/r5os/mesa-build/mesa-$MESA_VERSION.tar.xz
if [ ! -f "$tarball" ]; then
	curl -fsSL --retry 3 -o "$tarball.tmp" \
		"https://archive.mesa3d.org/mesa-$MESA_VERSION.tar.xz"
	mv "$tarball.tmp" "$tarball"
fi
echo "$MESA_SHA256  $tarball" | sha256sum -c -
if [ ! -d "$MESA" ]; then
	tar -xf "$tarball" -C $HOME/r5os/mesa-build
fi
if [ "$($HOME/r5os/mesa-build/bin/llvm-config --version)" != 23.1.6 ]; then
	echo "llvm-config is not LLVM 23.1.6: run distro/mesa/setup-llvm.sh" >&2
	exit 1
fi

# The WSI and EGL include <r5/r5_gpu_node.h>, which the R5 DRM library
# installs (libdrm-r5 -2 and newer).
if [ ! -f $HOME/r5os/r5-sysroot/include/r5/r5_gpu_node.h ]; then
	echo "build-radv: no r5/r5_gpu_node.h in $HOME/r5os/r5-sysroot:" \
		"run distro/mesa/build-libdrm.sh first" >&2
	exit 1
fi

CLC=$HOME/r5os/mesa-build/clc-$MESA_VERSION
if [ ! -x "$CLC/bin/mesa_clc" ] || [ ! -x "$CLC/bin/vtn_bindgen2" ]; then
	echo "no mesa_clc $MESA_VERSION for Linux: run distro/mesa/build-mesa-clc.sh" >&2
	exit 1
fi

# Mesa's own include/vulkan/vk_icd.h is the header the compiler finds first.
cp -f "$ROOT/distro/vulkan/include/vulkan/vk_icd.h" "$MESA/include/vulkan/vk_icd.h"
cp -f "$ROOT/distro/vulkan/include/vulkan/vulkan_r5.h" "$MESA/include/vulkan/vulkan_r5.h"
cp -f "$ROOT/distro/mesa/wsi/wsi_common_haiku.cpp" "$MESA/src/vulkan/wsi/wsi_common_haiku.cpp"
cp -f "$ROOT/distro/mesa/wsi/r5_late_picture.h" "$MESA/src/vulkan/wsi/r5_late_picture.h"
# #5548: R5's own app_server codes (AS_R5_SHARE_WAKE), which the WSI and
# the Zink patch of EGL include as <R5ServerProtocol.h>. The shared tree's
# headers/private/app has it only after an image build applied distro/rest,
# and this build runs before that (the image needs the package hashes).
# Mesa's include/ is on the path of both (inc_include) and comes before the
# tree's private/app (-idirafter), so this copy is the one they find.
cp -f "$ROOT/distro/rest/headers/private/app/R5ServerProtocol.h" \
	"$MESA/include/R5ServerProtocol.h"
sed -i 's/\r$//' "$MESA/include/vulkan/vk_icd.h" \
	"$MESA/include/vulkan/vulkan_r5.h" \
	"$MESA/include/R5ServerProtocol.h" \
	"$MESA/src/vulkan/wsi/r5_late_picture.h" \
	"$MESA/src/vulkan/wsi/wsi_common_haiku.cpp"

# The Mesa patches, in this order. Each run takes every file they touch fresh
# from the pinned tarball and applies them all, so the tree always holds the
# current revision of every patch. (Until 15 Dec 2026 a grep guard skipped a
# patch whose line was already there, so a changed patch, such as #5548's
# revision of haiku-zink-zerocopy.patch, never reached an existing tree.)
# One patch per line; a line starting with # is a note. POSIX sh: the build
# runs this script with sh (dash), which has no arrays.
MESA_PATCHES=$(sed -e 's/^[[:space:]]*//' -e '/^#/d' -e '/^$/d' <<'EOF'
haiku-libdrm-dep.patch
haiku-os-drm-ioctl.patch
haiku-errno-nonzero.patch
haiku-bo-cpu-map.patch
# GPU performance round 1, D5: a RADV buffer keeps its first map.
haiku-radv-map-keep.patch
haiku-sqtt-mutex.patch
# ANV (step I3b). The libdrm one needs haiku-libdrm-dep.patch first.
haiku-anv-libdrm-dep.patch
haiku-anv-intel-ioctl.patch
haiku-anv-errno-nonzero.patch
haiku-anv-bo-cpu-map.patch
# GPU performance round 1, D5: an ANV buffer keeps its first map.
haiku-anv-map-keep.patch
haiku-anv-state-table.patch
haiku-anv-no-syscall-h.patch
haiku-vk-image-drm-modifier.patch
# R5's futex (<R5Futex.h>) for util/futex: simple_mtx, the util_queue fences
# and ANV's pools wait on it. Needs a Haiku tree built with r5_futex_wait().
haiku-futex.patch
haiku-errno-sign.patch
# The program name in thread names and driconf: Haiku's branch asked for
# an image by team id and got stray bytes.
haiku-process-name.patch
haiku-view-surface.patch
haiku-radv-view-surface.patch
# Step I3c: ANV gets the same view surface. Needs haiku-view-surface.patch.
haiku-anv-view-surface.patch
# ANV keeps the render node path in 20 bytes; /dev/gpu/intel_extreme/0 is 24
# (X1, 13 Dec 2026: vkCreateDevice failed at the second open).
haiku-anv-device-path.patch
# X1 boot i7: ANV sized an imported buffer with lseek() on the R5 stand-in
# fd (0), so app_server refused every zero-copy window on Intel.
haiku-anv-import-size.patch
# Intel test, 29 Dec 2026: a refused buffer stopped app_server in
# mi_builder; and ANV halved the memory limit that R5 reports.
haiku-anv-refused-memory.patch
# Video on Intel without ANV_DEBUG: when the kernel names a video engine.
haiku-anv-video-engine.patch
# Step L6d: ANV on the cards of Intel's driver xe. Needs haiku-anv-map-keep.patch.
haiku-anv-xe.patch
# A copy into the buffer of the screen stays out of the cache.
haiku-anv-copy-buffer.patch
# And a shader that writes into it keeps out of the L3. Needs the patch above.
haiku-anv-outside-write.patch
# Haiku EGL links Zink. The M9 patch below needs this one first.
haiku-zink-link.patch
# M9: a Zink frame is read back into the window's bitmap, and the EGL driver
# chooses Zink when the radeon_hd settings say gpu_opengl true.
haiku-zink-present.patch
# M10: Zink by default when the GPU's availability bit is set; the reason
# "gpu not available" when it is not. Needs the M9 patch above.
haiku-zink-available.patch
# Phase 2: Zink zero-copy compositor sharing via AS_R5_SHARE_IMAGES (RADV),
# keeping the CPU readback path as fallback and on Lavapipe.
haiku-zink-zerocopy.patch
# #5335: EGL reads the settings of the driver whose render node it uses
# (intel_extreme on Intel), and a named "gpu_opengl true" uses a GPU that
# renders but is not release-supported. Needs the three patches above.
haiku-egl-driver-settings.patch
# #5335 review: EGL picks the render node by the one rule of r5_gpu_node.h
# (radeon_hd first), shared with app_server and the Vulkan WSI. Needs the
# patch above.
haiku-egl-render-node.patch
# GPU performance round 1, M2: Zink presents without a reply and with one
# flush per frame (gpu_zink_async), and a zero-copy share that stopped is
# tried again. Needs the patch above.
haiku-zink-async.patch
# #3968: a window's visual is cleared before it is filled in; a leftover
# number of samples made llvmpipe render it as multisample.
haiku-egl-visual.patch
EOF
)

# All patches go onto fresh copies in a staging folder first. A patch that
# needs fuzz or fails stops the build here, before the tree is touched.
# Then only files whose bytes changed are copied, so ninja rebuilds only
# what a patch changed.
stage=$(mktemp -d $HOME/r5os/mesa-build/patch-stage.XXXXXX)
trap 'rm -rf "${stage:?}"' EXIT
for name in $MESA_PATCHES; do
	sed -n 's#^+++ b/\([^	]*\).*#\1#p' "$ROOT/distro/mesa/patches/$name"
done | sort -u > "$stage/files"
sed "s#^#mesa-$MESA_VERSION/#" "$stage/files" > "$stage/members"
tar -xf "$tarball" -C "$stage" -T "$stage/members"
for name in $MESA_PATCHES; do
	if ! patch -p1 -d "$stage/mesa-$MESA_VERSION" --fuzz=0 --forward --batch \
			--no-backup-if-mismatch -r - \
			< "$ROOT/distro/mesa/patches/$name" > "$stage/patch.log" 2>&1; then
		cat "$stage/patch.log" >&2
		echo "build-radv: $name does not apply to Mesa $MESA_VERSION;" \
			"the tree is unchanged" >&2
		exit 1
	fi
done
while IFS= read -r file; do
	rm -f "${MESA:?}/${file:?}.orig" "${MESA:?}/${file:?}.rej"
	if ! cmp -s "$stage/mesa-$MESA_VERSION/$file" "$MESA/$file"; then
		cp -f "$stage/mesa-$MESA_VERSION/$file" "$MESA/$file"
		echo "build-radv: $file patched again"
	fi
done < "$stage/files"

cd "$MESA"
# meson keeps the machine files it read when build-radv was made, and
# --reconfigure does not read a changed native.ini or haiku-cross.txt again
# (I3b: mesa_clc was "found: NO"). A hash of both is kept in the build
# folder; when it differs, or is missing, the folder is made again.
stamp=build-radv/r5-machine-files.sha256
. "$ROOT/distro/mesa/r5-build-paths.sh"
machine=$R5_MESA_BUILD/machine-files
mkdir -p "$machine"
r5_machine_file "$ROOT/distro/mesa/haiku-cross.txt" "$machine/haiku-cross.txt"
r5_machine_file "$ROOT/distro/mesa/native.ini" "$machine/native.ini"
want=$(cat "$machine/haiku-cross.txt" "$machine/native.ini" \
	| sha256sum | cut -d' ' -f1)
# meson also keeps where they were. That can be a worktree that is gone.
if [ -d build-radv ] && { [ "$(cat "$stamp" 2>/dev/null)" != "$want" ] \
		|| ! grep -qF "'$machine/native.ini'" \
			build-radv/meson-private/cmd_line.txt; }; then
	echo "haiku-cross.txt or native.ini changed: build-radv is made again"
	rm -rf build-radv
fi
# Video decoding (docs/design/VIDEO-DECODE.md): the free formats, which is
# Mesa's default, and the decoders of H.264 and H.265 (the owner's choice,
# 27 Dec 2026). No encoder of those two and no VC-1. The driver only offers a
# format when the kernel driver has a video engine that runs.
VIDEO_CODECS=all_free,h264dec,h265dec
setup="python3 $HOME/r5os/mesa-build/meson-1.7.0/meson.py setup build-radv"
if [ -f build-radv/build.ninja ]; then
	setup="$setup --reconfigure"
fi
$setup \
	--cross-file="$machine/haiku-cross.txt" \
	--native-file="$machine/native.ini" \
	-Degl=enabled -Dglvnd=enabled -Dglx=disabled -Dplatforms=haiku \
	-Dgallium-rusticl=false -Dgallium-drivers=llvmpipe,zink \
	-Dvulkan-drivers=amd,intel,swrast -Dmesa-clc=system -Dllvm=enabled \
	-Dvideo-codecs=$VIDEO_CODECS \
	-Dprefix=$HOME/r5os/mesa-build/sysroot -Dlibdir=lib \
	-Dbuildtype=release -Db_ndebug=true
# An existing build directory keeps its old c_args. Put the platform
# define back, then reconfigure so ninja sees it.
python3 "$ROOT/distro/mesa/ensure-cargs.py"
python3 $HOME/r5os/mesa-build/meson-1.7.0/meson.py setup --reconfigure build-radv \
	--cross-file="$machine/haiku-cross.txt" \
	--native-file="$machine/native.ini" \
	-Degl=enabled -Dglvnd=enabled -Dglx=disabled -Dplatforms=haiku \
	-Dgallium-rusticl=false -Dgallium-drivers=llvmpipe,zink \
	-Dvulkan-drivers=amd,intel,swrast -Dmesa-clc=system -Dllvm=enabled \
	-Dvideo-codecs=$VIDEO_CODECS \
	-Dprefix=$HOME/r5os/mesa-build/sysroot -Dlibdir=lib \
	-Dbuildtype=release -Db_ndebug=true
echo "$want" > "$stamp"
ninja -C build-radv src/gallium/targets/lavapipe/libvulkan_lvp.so \
	src/amd/vulkan/libvulkan_radeon.so src/intel/vulkan/libvulkan_intel.so \
	src/egl/libEGL_mesa.so.0.0.0
# Mesa 26: every Mesa package is made new from this build (no repack of
# an older package, which kept the LLVM 21 requirement).
python3 "$ROOT/scripts/build-gpu-packages.py" mesa
