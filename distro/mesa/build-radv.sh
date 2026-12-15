#!/bin/sh
# Cross build of Mesa 26.3.2 with RADV and Zink (#5248).
# Mesa 26.3.2: https://archive.mesa3d.org/mesa-26.3.2.tar.xz, sha256
# a517285df253e605b5f5cb3ed600c2b2d44540e32ce46aa118d244bec89b103d.
# libdrm 2.4.134 (Mesa 26 needs 2.4.133 or newer) is built with
# distro/mesa/build-libdrm.sh (distro/graphics/libdrm-r5/haiku.py) and installed in
# /home/nickr/r5os/r5-sysroot first (sha256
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
MESA=/home/nickr/r5os/mesa-build/mesa-$MESA_VERSION
export PATH=/home/nickr/r5os/mesa-build:/home/nickr/r5os/mesa-build/bin:/usr/bin:/bin

# The cross compiler's sysroot is links into jam's packaging folder of the
# shared Haiku tree (hpkg_-haiku_devel.hpkg/contents). A jam that repacks
# haiku_devel removes and remakes those headers, and a configure test or a
# compile in that moment finds no limits.h (12 Dec 2026: "library 'dl' not
# found" in a fresh setup during a stick build). So this build takes the
# same lock as scripts/build-lock.sh, which needs bash; this is sh.
if [ "${R5_BUILD_LOCK_HELD:-}" != 1 ]; then
	R5_BUILD_LOCK_FILE=${R5_BUILD_LOCK_FILE:-/home/nickr/r5os/.r5-build.lock}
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
SYSROOT_HEADERS=/home/nickr/r5os/haiku/generated.x86_64/cross-tools-x86_64/sysroot/boot/system/develop/headers
if [ ! -f "$SYSROOT_HEADERS/posix/limits.h" ] || [ ! -f "$SYSROOT_HEADERS/posix/dlfcn.h" ] \
	|| [ ! -f "$SYSROOT_HEADERS/os/kernel/R5Futex.h" ]; then
	echo "build-radv: the Haiku headers are not in the cross sysroot" \
		"($SYSROOT_HEADERS); build the Haiku tree first" >&2
	exit 1
fi

# The pinned source. A wrong hash stops here.
if [ ! -d "$MESA" ]; then
	tarball=/home/nickr/r5os/mesa-build/mesa-$MESA_VERSION.tar.xz
	if [ ! -f "$tarball" ]; then
		curl -fsSL --retry 3 -o "$tarball.tmp" \
			"https://archive.mesa3d.org/mesa-$MESA_VERSION.tar.xz"
		mv "$tarball.tmp" "$tarball"
	fi
	echo "$MESA_SHA256  $tarball" | sha256sum -c -
	tar -xf "$tarball" -C /home/nickr/r5os/mesa-build
fi
if [ "$(/home/nickr/r5os/mesa-build/bin/llvm-config --version)" != 23.1.6 ]; then
	echo "llvm-config is not LLVM 23.1.6: run distro/mesa/setup-llvm.sh" >&2
	exit 1
fi

# The WSI and EGL include <r5/r5_gpu_node.h>, which the R5 DRM library
# installs (libdrm-r5 -2 and newer).
if [ ! -f /home/nickr/r5os/r5-sysroot/include/r5/r5_gpu_node.h ]; then
	echo "build-radv: no r5/r5_gpu_node.h in /home/nickr/r5os/r5-sysroot:" \
		"run distro/mesa/build-libdrm.sh first" >&2
	exit 1
fi

CLC=/home/nickr/r5os/mesa-build/clc-$MESA_VERSION
if [ ! -x "$CLC/bin/mesa_clc" ] || [ ! -x "$CLC/bin/vtn_bindgen2" ]; then
	echo "no mesa_clc $MESA_VERSION for Linux: run distro/mesa/build-mesa-clc.sh" >&2
	exit 1
fi

# Mesa's own include/vulkan/vk_icd.h is the header the compiler finds first.
cp -f "$ROOT/distro/vulkan/include/vulkan/vk_icd.h" "$MESA/include/vulkan/vk_icd.h"
cp -f "$ROOT/distro/vulkan/include/vulkan/vulkan_r5.h" "$MESA/include/vulkan/vulkan_r5.h"
cp -f "$ROOT/distro/mesa/wsi/wsi_common_haiku.cpp" "$MESA/src/vulkan/wsi/wsi_common_haiku.cpp"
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
	"$MESA/src/vulkan/wsi/wsi_common_haiku.cpp"

# The RADV and libdrm build patches. Each guard is a line the patch adds.
if ! grep -q 'system_has_kms_drm or with_amd_vk' "$MESA/meson.build"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-libdrm-dep.patch"
fi
if ! grep -q 'libdrm translates the Linux request' "$MESA/src/util/os_drm.h"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-os-drm-ioctl.patch"
fi
if ! grep -q 'On Haiku that value is positive' "$MESA/src/amd/vulkan/winsys/amdgpu/radv_amdgpu_winsys.c"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-errno-nonzero.patch"
fi
if ! grep -q 'r5_bo_cpu_map' "$MESA/src/amd/common/ac_linux_drm.c"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-bo-cpu-map.patch"
fi
# GPU performance round 1, D5: a RADV buffer keeps its first map.
if ! grep -q 'r5_map' "$MESA/src/amd/vulkan/winsys/amdgpu/radv_amdgpu_bo.h"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-radv-map-keep.patch"
fi
if ! grep -q 'ac_sqtt_init already ran' "$MESA/src/amd/vulkan/tools/radv_sqtt.c"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-sqtt-mutex.patch"
fi
# ANV (step I3b). The libdrm one needs haiku-libdrm-dep.patch first.
if ! grep -q 'or with_amd_vk or with_intel_vk' "$MESA/meson.build"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-anv-libdrm-dep.patch"
fi
if ! grep -q 'libdrm translates the Linux i915 request' "$MESA/src/intel/common/intel_gem.h"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-anv-intel-ioctl.patch"
fi
if ! grep -q 'which is positive on Haiku' "$MESA/src/intel/common/i915/intel_gem.h"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-anv-errno-nonzero.patch"
fi
if ! grep -q 'r5_bo_cpu_map' "$MESA/src/intel/vulkan/i915/anv_kmd_backend.c"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-anv-bo-cpu-map.patch"
fi
# GPU performance round 1, D5: an ANV buffer keeps its first map.
if ! grep -q 'r5_map' "$MESA/src/intel/vulkan/anv_private.h"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-anv-map-keep.patch"
fi
if ! grep -q 'BFS has no sparse files' "$MESA/src/intel/vulkan/anv_allocator.c"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-anv-state-table.patch"
fi
if ! grep -q 'Haiku has no sys/syscall.h' "$MESA/src/intel/vulkan/anv_gem_stubs.c"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-anv-no-syscall-h.patch"
fi
if ! grep -q 'ANV reads drm_format_mod without a guard' "$MESA/src/vulkan/runtime/vk_image.h"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-vk-image-drm-modifier.patch"
fi
# R5's futex (<R5Futex.h>) for util/futex: simple_mtx, the util_queue fences
# and ANV's pools wait on it. Needs a Haiku tree built with r5_futex_wait().
if ! grep -q 'r5_futex_wait() and r5_futex_wake() in libroot' "$MESA/src/util/futex.c"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-futex.patch"
fi
if ! grep -q 'os_drm_neg_errno' "$MESA/src/util/os_drm.h"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-errno-sign.patch"
fi
# The program name in thread names and driconf: Haiku's branch asked for
# an image by team id and got stray bytes.
if ! grep -q 'R5: get_image_info() takes an image id' "$MESA/src/util/u_process.c"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-process-name.patch"
fi

if ! grep -q 'VK_ICD_WSI_PLATFORM_VIEW_RFIVE + 1' "$MESA/src/vulkan/wsi/wsi_common.h"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-view-surface.patch"
fi
if ! grep -q 'wsi_view_r5_init_wsi' "$MESA/src/amd/vulkan/radv_wsi.c" \
	|| ! grep -q 'defined(VK_USE_PLATFORM_VIEW_RFIVE)' "$MESA/src/amd/vulkan/radv_wsi.h" \
	|| ! grep -q 'ifndef VK_USE_PLATFORM_VIEW_RFIVE' "$MESA/src/amd/vulkan/radv_wsi.c"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-radv-view-surface.patch"
fi
# Step I3c: ANV gets the same view surface. Needs haiku-view-surface.patch.
if ! grep -q 'wsi_view_r5_init_wsi' "$MESA/src/intel/vulkan/anv_wsi.c"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-anv-view-surface.patch"
fi
# ANV keeps the render node path in 20 bytes; /dev/gpu/intel_extreme/0 is 24
# (X1, 13 Dec 2026: vkCreateDevice failed at the second open).
if ! grep -q 'room for "/dev/gpu/<driver>/<n>"' "$MESA/src/intel/vulkan/anv_private.h"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-anv-device-path.patch"
fi
# X1 boot i7: ANV sized an imported buffer with lseek() on the R5 stand-in
# fd (0), so app_server refused every zero-copy window on Intel.
if ! grep -q 'r5_drm_import_bytes' "$MESA/src/intel/vulkan/anv_allocator.c"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-anv-import-size.patch"
fi
# Haiku EGL links Zink. The M9 patch below needs this one first.
if ! grep -q 'driver_zink, idep_xmlconfig' "$MESA/src/egl/meson.build"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-zink-link.patch"
fi
# M9: a Zink frame is read back into the window's bitmap, and the EGL driver
# chooses Zink when the radeon_hd settings say gpu_opengl true. The last
# grep is the newest hunk, so an older revision of the patch fails loudly.
if ! grep -q 'present_data' "$MESA/src/gallium/frontends/hgl/hgl_context.h" \
	|| ! grep -q 'r5_gl_create_screen' "$MESA/src/egl/drivers/haiku/egl_haiku.cpp" \
	|| ! grep -q 'another account' "$MESA/src/egl/drivers/haiku/egl_haiku.cpp"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-zink-present.patch"
fi
# M10: Zink by default when the GPU's availability bit is set; the reason
# "gpu not available" when it is not. Needs the M9 patch above.
if ! grep -q 'r5_gl_gpu_available' "$MESA/src/egl/drivers/haiku/egl_haiku.cpp"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-zink-available.patch"
fi
# Phase 2: Zink zero-copy compositor sharing via AS_R5_SHARE_IMAGES (RADV),
# keeping the CPU readback path as fallback and on Lavapipe.
if ! grep -q 'r5_zink_share_setup' "$MESA/src/egl/drivers/haiku/egl_haiku.cpp"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-zink-zerocopy.patch"
fi
# #5335: EGL reads the settings of the driver whose render node it uses
# (intel_extreme on Intel), and a named "gpu_opengl true" uses a GPU that
# renders but is not release-supported. Needs the three patches above.
if ! grep -q '#5335: the settings file of the driver' "$MESA/src/egl/drivers/haiku/egl_haiku.cpp"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-egl-driver-settings.patch"
fi
# #5335 review: EGL picks the render node by the one rule of r5_gpu_node.h
# (radeon_hd first), shared with app_server and the Vulkan WSI. Needs the
# patch above.
if ! grep -q "the one rule of r5_gpu_node.h" "$MESA/src/egl/drivers/haiku/egl_haiku.cpp"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-egl-render-node.patch"
fi
# GPU performance round 1, M2: Zink presents without a reply and with one
# flush per frame (gpu_zink_async), and a zero-copy share that stopped is
# tried again. Needs the patch above.
if ! grep -q 'gpu_zink_async' "$MESA/src/egl/drivers/haiku/egl_haiku.cpp"; then
	patch -p1 -d "$MESA" < "$ROOT/distro/mesa/patches/haiku-zink-async.patch"
fi

cd "$MESA"
# meson keeps the machine files it read when build-radv was made, and
# --reconfigure does not read a changed native.ini or haiku-cross.txt again
# (I3b: mesa_clc was "found: NO"). A hash of both is kept in the build
# folder; when it differs, or is missing, the folder is made again.
stamp=build-radv/r5-machine-files.sha256
want=$(cat "$ROOT/distro/mesa/haiku-cross.txt" "$ROOT/distro/mesa/native.ini" \
	| tr -d '\r' | sha256sum | cut -d' ' -f1)
if [ -d build-radv ] && [ "$(cat "$stamp" 2>/dev/null)" != "$want" ]; then
	echo "haiku-cross.txt or native.ini changed: build-radv is made again"
	rm -rf build-radv
fi
setup="python3 /home/nickr/r5os/mesa-build/meson-1.7.0/meson.py setup build-radv"
if [ -f build-radv/build.ninja ]; then
	setup="$setup --reconfigure"
fi
$setup \
	--cross-file="$ROOT/distro/mesa/haiku-cross.txt" \
	--native-file="$ROOT/distro/mesa/native.ini" \
	-Degl=enabled -Dglvnd=enabled -Dglx=disabled -Dplatforms=haiku \
	-Dgallium-rusticl=false -Dgallium-drivers=llvmpipe,zink \
	-Dvulkan-drivers=amd,intel,swrast -Dmesa-clc=system -Dllvm=enabled \
	-Dprefix=/home/nickr/r5os/mesa-build/sysroot -Dlibdir=lib \
	-Dbuildtype=release -Db_ndebug=true
# An existing build directory keeps its old c_args. Put the platform
# define back, then reconfigure so ninja sees it.
python3 "$ROOT/distro/mesa/ensure-cargs.py"
python3 /home/nickr/r5os/mesa-build/meson-1.7.0/meson.py setup --reconfigure build-radv \
	--cross-file="$ROOT/distro/mesa/haiku-cross.txt" \
	--native-file="$ROOT/distro/mesa/native.ini" \
	-Degl=enabled -Dglvnd=enabled -Dglx=disabled -Dplatforms=haiku \
	-Dgallium-rusticl=false -Dgallium-drivers=llvmpipe,zink \
	-Dvulkan-drivers=amd,intel,swrast -Dmesa-clc=system -Dllvm=enabled \
	-Dprefix=/home/nickr/r5os/mesa-build/sysroot -Dlibdir=lib \
	-Dbuildtype=release -Db_ndebug=true
echo "$want" > "$stamp"
ninja -C build-radv src/gallium/targets/lavapipe/libvulkan_lvp.so \
	src/amd/vulkan/libvulkan_radeon.so src/intel/vulkan/libvulkan_intel.so \
	src/egl/libEGL_mesa.so.0.0.0
# Mesa 26: every Mesa package is made new from this build (no repack of
# an older package, which kept the LLVM 21 requirement).
python3 "$ROOT/scripts/build-gpu-packages.py" mesa
