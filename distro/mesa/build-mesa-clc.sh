#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Native mesa_clc and vtn_bindgen2 for the Mesa cross build (#5262, step I3b
# of docs/design/INTEL-GPU-PLAN.md). ANV's internal shaders are OpenCL C
# (src/intel/shaders/*.cl). The build compiles them with mesa_clc to SPIR-V
# and turns that into C with vtn_bindgen2. Both run on the build machine, so
# they are built here from the same pinned tarball, for Linux, before
# build-radv.sh. Mesa's own docs/android.rst describes the same two steps.
#
# They need LLVM, Clang, SPIRV-LLVM-Translator and SPIRV-Tools for Linux.
# sudo apt is not available here, so the Ubuntu 26.04 packages are fetched
# with apt-get download (no root) and unpacked into $DEPS, as mako was. None
# of them is shipped: only the SPIR-V of Mesa's own MIT shaders goes into
# libvulkan_intel.so. Licences: docs/LICENSING.md, "Build tools".
#
# Output: $CLC/bin/mesa_clc and $CLC/bin/vtn_bindgen2. native.ini points at
# them, and build-radv.sh passes -Dmesa-clc=system.
set -e
ROOT=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
MESA_VERSION=26.3.2
MESA_SHA256=a517285df253e605b5f5cb3ed600c2b2d44540e32ce46aa118d244bec89b103d
BUILD=/home/nickr/r5os/mesa-build
MESA=$BUILD/mesa-$MESA_VERSION
CLC=$BUILD/clc-$MESA_VERSION
DEPS=$BUILD/clc-deps
LLVM_MAJOR=21
# $BUILD/bin holds the cross build's pkg-config and llvm-config wrappers for
# Haiku; this native build must not find them. $BUILD has the native ninja.
export PATH=$BUILD:/usr/bin:/bin
PKGCONF=/usr/bin/pkg-config

# The same pinned source as build-radv.sh.
if [ ! -d "$MESA" ]; then
	tarball=$BUILD/mesa-$MESA_VERSION.tar.xz
	if [ ! -f "$tarball" ]; then
		curl -fsSL --retry 3 -o "$tarball.tmp" \
			"https://archive.mesa3d.org/mesa-$MESA_VERSION.tar.xz"
		mv "$tarball.tmp" "$tarball"
	fi
	echo "$MESA_SHA256  $tarball" | sha256sum -c -
	tar -xf "$tarball" -C "$BUILD"
fi

# LLVM and Clang 21 are Ubuntu 26.04's (libllvm21 is already installed).
# The translator must match LLVM's major and minor version (meson.build).
if [ ! -x "$DEPS/usr/lib/llvm-$LLVM_MAJOR/bin/llvm-config" ]; then
	rm -rf "$DEPS" "$DEPS.debs"
	mkdir -p "$DEPS" "$DEPS.debs"
	(cd "$DEPS.debs" && apt-get download \
		libllvm21=1:21.1.8-6ubuntu1 \
		llvm-21=1:21.1.8-6ubuntu1 \
		llvm-21-dev=1:21.1.8-6ubuntu1 \
		llvm-21-tools=1:21.1.8-6ubuntu1 \
		libclang-cpp21=1:21.1.8-6ubuntu1 \
		libclang-cpp21-dev=1:21.1.8-6ubuntu1 \
		libclang-21-dev=1:21.1.8-6ubuntu1 \
		libclang-common-21-dev=1:21.1.8-6ubuntu1 \
		libllvmspirvlib21.1=21.1.5-1 \
		libllvmspirvlib-21-dev=21.1.5-1 \
		spirv-tools=2026.1-1 \
		spirv-tools-dev=2026.1-1 \
		spirv-tools-headers=2026.1-1)
	for deb in "$DEPS.debs"/*.deb; do
		dpkg-deb -x "$deb" "$DEPS"
	done
	# An absolute link points at the host's /usr, where these files are
	# not installed. Point it into $DEPS.
	find "$DEPS" -type l | while read -r link; do
		target=$(readlink "$link")
		case "$target" in
		/*) ln -sfn "$DEPS$target" "$link" ;;
		esac
	done
fi

# The .pc files say prefix /usr. Rewritten at every run, so a fix here also
# reaches deps that are already unpacked. Ubuntu's LLVMSPIRVLib.pc says
# libdir=${prefix}/lib while the library is in usr/lib/x86_64-linux-gnu; on
# Ubuntu itself the linker's default path hides that. So every -l of a .pc
# must be found in its libdir, or in one of the deps' library folders, which
# is then added with -L. A library that is in neither is reported.
rm -rf "$DEPS/pkgconfig"
mkdir -p "$DEPS/pkgconfig"
for pc in "$DEPS"/usr/lib/x86_64-linux-gnu/pkgconfig/*.pc \
	"$DEPS"/usr/lib/llvm-$LLVM_MAJOR/lib/pkgconfig/*.pc \
	"$DEPS"/usr/share/pkgconfig/*.pc; do
	[ -f "$pc" ] || continue
	sed "s|/usr/|$DEPS/usr/|g; s|=/usr\$|=$DEPS/usr|" "$pc" \
		> "$DEPS/pkgconfig/$(basename "$pc")"
done
for pc in "$DEPS"/pkgconfig/*.pc; do
	name=$(basename "$pc" .pc)
	libdir=$(PKG_CONFIG_PATH="$DEPS/pkgconfig" "$PKGCONF" --variable=libdir "$name")
	if [ -z "$libdir" ]; then
		echo "$name.pc: $PKGCONF gives no libdir" >&2
		exit 1
	fi
	for flag in $(PKG_CONFIG_PATH="$DEPS/pkgconfig" "$PKGCONF" --libs-only-l "$name"); do
		lib=${flag#-l}
		found=
		for dir in "$libdir" "$DEPS/usr/lib/x86_64-linux-gnu" \
			"$DEPS/usr/lib/llvm-$LLVM_MAJOR/lib"; do
			if [ -e "$dir/lib$lib.so" ] || [ -e "$dir/lib$lib.a" ]; then
				found=$dir
				break
			fi
		done
		if [ -z "$found" ]; then
			echo "$name.pc: lib$lib is not in $libdir or the deps" >&2
			exit 1
		fi
		if [ "$found" != "$libdir" ] && ! grep -q "^Libs:.* -L$found " "$pc"; then
			sed -i "s|^Libs:|Libs: -L$found|" "$pc"
			echo "$name.pc: -L$found for lib$lib"
		fi
	done
done
for pc in LLVMSPIRVLib SPIRV-Tools; do
	if [ ! -f "$DEPS/pkgconfig/$pc.pc" ]; then
		echo "$pc.pc is not in $DEPS/pkgconfig" >&2
		exit 1
	fi
done

cat > "$BUILD/clc-native.ini" <<EOF
[binaries]
c = '/usr/bin/gcc'
cpp = '/usr/bin/g++'
pkg-config = '$PKGCONF'
llvm-config = '$DEPS/usr/lib/llvm-$LLVM_MAJOR/bin/llvm-config'
EOF

LIBS=$DEPS/usr/lib/x86_64-linux-gnu:$DEPS/usr/lib/llvm-$LLVM_MAJOR/lib
cd "$MESA"
# Always a fresh build folder: meson keeps dependency results ("(cached)")
# across --reconfigure, so a fixed .pc or native file would not be read.
# This build is small (about 400 steps).
rm -rf build-clc
setup="python3 $BUILD/meson-1.7.0/meson.py setup build-clc"
PKG_CONFIG_PATH=$DEPS/pkgconfig:/usr/lib/x86_64-linux-gnu/pkgconfig:/usr/share/pkgconfig \
$setup \
	--native-file="$BUILD/clc-native.ini" \
	-Dprefix="$CLC" -Dlibdir=lib -Dbuildtype=release -Dstrip=true \
	-Dplatforms= -Dgallium-drivers= -Dvulkan-drivers= \
	-Dllvm=enabled -Dshared-llvm=enabled \
	-Dmesa-clc=enabled -Dinstall-mesa-clc=true \
	-Dmesa-clc-bundle-headers=enabled \
	-Dc_link_args="-Wl,-rpath,$LIBS" -Dcpp_link_args="-Wl,-rpath,$LIBS"
ninja -C build-clc src/compiler/clc/mesa_clc src/compiler/spirv/vtn_bindgen2
mkdir -p "$CLC/bin"
cp -f build-clc/src/compiler/clc/mesa_clc build-clc/src/compiler/spirv/vtn_bindgen2 "$CLC/bin/"
# Both must start here; a missing library shows now, not in the cross build.
for tool in mesa_clc vtn_bindgen2; do
	if ldd "$CLC/bin/$tool" | grep -q 'not found'; then
		ldd "$CLC/bin/$tool" >&2
		exit 1
	fi
done
"$CLC/bin/mesa_clc" --help > /dev/null
echo "ok mesa_clc $MESA_VERSION in $CLC/bin"
