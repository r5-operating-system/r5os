#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Build libpdfium.a for R5 (x86_64) with PDFium's own GN files, Haiku's
# cross GCC 13.3 and the system FreeType, ICU, zlib, libpng and
# libjpeg-turbo. Run in WSL after fetch-pdfium.sh. Output:
# $PDFIUM_OUT/obj/libpdfium.a. Left out: V8, XFA, Skia, partition_alloc,
# brotli and the Rust codecs (docs/PDFIUM-LICENSE-REPORT.md).

set -e
HERE=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
. "$HERE/pins.sh"
P=$PDFIUM_WORK/pdfium
OUT=${PDFIUM_OUT:-$PDFIUM_WORK/out-x86_64}
test "$(git -C "$P" rev-parse HEAD)" = "$PDFIUM_COMMIT"

"$CROSS/bin/x86_64-unknown-haiku-g++" --version | head -1 | grep -q ' 13\.3\.0$'

# R5's GN pieces: the cross toolchain, the system ICU and libjpeg-turbo,
# HarfBuzz 14.2.0 and the file gclient would write.
put() {
	# put <file in gn/> <path in the PDFium tree>
	mkdir -p "$(dirname "$P/$2")"
	sed 's/\r$//' "$HERE/gn/$1" > "$P/$2"
}
put toolchain/BUILD.gn build/toolchain/r5/BUILD.gn
put icu/BUILD.gn third_party/icu/BUILD.gn
put libjpeg_turbo/BUILD.gn third_party/libjpeg_turbo/BUILD.gn
put harfbuzz/BUILD.gn third_party/harfbuzz/BUILD.gn
put gclient_args.gni build/config/gclient_args.gni

# Empty targets for what only PDFium's tests use. The root BUILD.gn names
# them, so GN must find them, but //:pdfium does not build them.
stub() {
	# stub <directory in the PDFium tree> <target>...
	d=$1; shift
	mkdir -p "$P/$d"
	: > "$P/$d/BUILD.gn"
	for t in "$@"; do printf 'group("%s") {\n}\n' "$t" >> "$P/$d/BUILD.gn"; done
}
stub third_party/test_fonts test_fonts
stub third_party/simdutf simdutf

# R5 patches to PDFium, Chromium's //build and Abseil, each idempotent;
# the name says where (build-*, abseil-*, pdfium-*).
for patch in "$HERE"/patches/*.patch; do
	[ -e "$patch" ] || continue
	dir=$P
	case $(basename "$patch") in
		build-*) dir=$P/build ;;
		abseil-*) dir=$P/third_party/abseil-cpp ;;
	esac
	if sed 's/\r$//' "$patch" | git -C "$dir" apply --check 2>/dev/null; then
		sed 's/\r$//' "$patch" | git -C "$dir" apply
		echo "patch: applied $(basename "$patch")"
	else
		sed 's/\r$//' "$patch" | git -C "$dir" apply --reverse --check
		echo "patch: $(basename "$patch") already applied"
	fi
done

# The system libraries: headers from Haiku's build packages. ICU goes
# through R5's GN file, FreeType through Chromium's pkg-config route
# (use_system_freetype, which also makes PDFium define the PostScript glyph
# table that FreeType does not export), the others through CPATH. The
# translator links the shared libraries.
FT=$BUILD_PACKAGES/freetype-2.14.3-1-x86_64
ICU=$BUILD_PACKAGES/icu74-74.1-6-x86_64
PNG=$BUILD_PACKAGES/libpng16-1.6.53-1-x86_64
JPEG=$BUILD_PACKAGES/libjpeg_turbo-3.1.4.1-1-x86_64
ZLIB=$BUILD_PACKAGES/zlib-1.3.2-1-x86_64
for d in "$FT" "$ICU" "$PNG" "$JPEG" "$ZLIB"; do
	test -d "$d/develop/headers" || { echo "missing $d/develop/headers"; exit 1; }
done
export CPATH="$PNG/develop/headers:$JPEG/develop/headers:$ZLIB/develop/headers"

# WSL has no pkg-config for Haiku. This one answers the only question
# Chromium's pkg-config.py asks here: the flags of freetype2.
mkdir -p "$PDFIUM_WORK/bin"
PKGCONFIG=$PDFIUM_WORK/bin/pkg-config
{
	echo '#!/bin/sh'
	echo '# Written by distro/pdfium/build-pdfium.sh.'
	echo 'case "$*" in'
	echo "*--cflags*freetype2*) echo \"-I$FT/develop/headers/freetype2 -lfreetype\" ;;"
	echo '*--modversion*freetype2*) echo 26.6.20 ;;'
	echo '*) echo ;;'
	echo 'esac'
} > "$PKGCONFIG"
chmod +x "$PKGCONFIG"

ARGS="
target_os=\"linux\" target_cpu=\"x64\"
custom_toolchain=\"//build/toolchain/r5:x64\"
host_toolchain=\"//build/toolchain/r5:x64\"
r5_cross=\"$CROSS\"
r5_home=\"$HOME\"
r5_icu_headers=\"$ICU/develop/headers\"
pkg_config=\"$PKGCONFIG\"
is_clang=false is_debug=false is_official_build=false
is_component_build=false symbol_level=0 treat_warnings_as_errors=false
use_sysroot=false use_custom_libcxx=false use_remoteexec=false
use_glib=false use_ozone=false
pdf_is_standalone=true pdf_is_complete_lib=true
pdf_enable_v8=false pdf_enable_xfa=false pdf_use_skia=false
pdf_use_partition_alloc=false pdf_enable_fontations=false
pdf_enable_rust_bmp=false pdf_enable_rust_jpeg=false pdf_enable_rust_png=false
pdf_enable_brotli=false pdf_bundle_freetype=false use_system_freetype=true
use_gio=false
use_system_zlib=true use_system_libpng=true use_system_libjpeg=true
use_system_lcms2=false use_system_libopenjpeg2=false
"
ARGS=$(echo $ARGS)

# The compiler reads the cross-tools sysroot of the shared Haiku tree,
# which a jam in another session rewrites: hold the build lock.
. "$HERE/../../scripts/build-lock.sh"

"$GN" gen "$OUT" --root="$P" --root-target=//:pdfium --script-executable=python3 --args="$ARGS"
"$NINJA" -C "$OUT" ${PDFIUM_NINJA_FLAGS:-} pdfium
ls -l "$OUT/obj/libpdfium.a"
