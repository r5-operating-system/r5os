# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Where build-libdrm.sh and build-radv.sh read and write. Sourced, POSIX sh.
# Every path can be set from the environment; the defaults are the shared
# WSL folders the lead's image build uses. A session that builds Mesa or
# libdrm in its own folder sets them all, plus R5_BUILD_LOCK=none, so it
# neither takes the shared build lock nor reads what an image build writes:
#
#   R5_HAIKU       the Haiku tree: generated.x86_64/cross-tools-x86_64 (the
#                  cross compiler and its sysroot), headers/private/app and
#                  headers/private/shared, and the host tool package
#   R5_MESA_TOOLS  read only: meson-1.7.0, bin (llvm-config, pkg-config,
#                  glslangValidator), pkgconfig, clc-<version>, ninja
#   R5_MESA_BUILD  the Mesa tarball, its tree, build-radv and the install
#                  prefix sysroot (which starts as a copy of the shared one:
#                  libglvnd, the Vulkan loader)
#   R5_SYSROOT     the R5 DRM library's install prefix
#   R5_SRC_THIRD   the libdrm tarball and its tree
R5_HAIKU=${R5_HAIKU:-/home/nickr/r5os/haiku}
R5_MESA_TOOLS=${R5_MESA_TOOLS:-/home/nickr/r5os/mesa-build}
R5_MESA_BUILD=${R5_MESA_BUILD:-/home/nickr/r5os/mesa-build}
R5_SYSROOT=${R5_SYSROOT:-/home/nickr/r5os/r5-sysroot}
R5_SRC_THIRD=${R5_SRC_THIRD:-/home/nickr/r5os/src-third}
export R5_HAIKU R5_MESA_TOOLS R5_MESA_BUILD R5_SYSROOT R5_SRC_THIRD

# The meson machine files name the shared folders. r5_machine_file writes a
# copy with the folders above; with the defaults it is the same text.
r5_machine_file() {
	sed -e 's/\r$//' \
		-e 's#/home/nickr/r5os/mesa-build/sysroot#@R5_MESA_BUILD@/sysroot#g' \
		-e "s#/home/nickr/r5os/mesa-build#$R5_MESA_TOOLS#g" \
		-e "s#@R5_MESA_BUILD@#$R5_MESA_BUILD#g" \
		-e "s#/home/nickr/r5os/haiku#$R5_HAIKU#g" \
		-e "s#/home/nickr/r5os/r5-sysroot#$R5_SYSROOT#g" \
		"$1" > "$2"
}
