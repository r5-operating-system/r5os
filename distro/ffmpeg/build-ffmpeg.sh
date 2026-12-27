#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Cross-build FFmpeg for R5's Media Kit plugin (#6265, step A1 of
# docs/design/VIDEO-DECODE.md) and pack:
#   r5_ffmpeg         the six libraries. The build of R5 puts them in the
#                     package of the plugin, haiku_datatranslators
#                     (build/jam/packages/HaikuDataTranslators); this package
#                     itself is not on an image
#   r5_ffmpeg_devel   headers and link libraries, only for the build
#   r5_ffmpeg-<version>-source.tar.xz   the release archive, our patches and
#                     this recipe: the source that LGPL-2.1 asks for
#
# LGPL-2.1-or-later: no --enable-gpl, --enable-version3 or --enable-nonfree.
# The libraries have names and symbol versions of their own, so they stand
# next to the ffmpeg6 and ffmpeg8 packages of HaikuPorts, also in one
# process. Which formats and libraries, and why: docs/FFMPEG.md.
#
# Run in WSL after a Haiku build (it needs the cross tools and libroot, and
# the NASM of the host). It writes only in FFMPEG_WORK and in the output
# folder (first argument; distro/packages/x86_64 without one). Publishing
# follows distro/packages/README.md and needs the owner's OK.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
HERE="$ROOT/distro/ffmpeg"
source "$HERE/pins.sh"
OUT_DIR="$(realpath -m "${1:-$ROOT/distro/packages/x86_64}")"

VER=$FFMPEG_VER
REV=$FFMPEG_REV
DL="$FFMPEG_WORK/download"
DEPROOT="$FFMPEG_WORK/deps"
SRC="$FFMPEG_WORK/ffmpeg-$VER"
BUILD="$FFMPEG_WORK/build"
INSTALL="$FFMPEG_WORK/install"
TOOLS="$FFMPEG_WORK/tools"
STAGE_RT="$FFMPEG_WORK/r5_ffmpeg-pkg"
STAGE_DEV="$FFMPEG_WORK/r5_ffmpeg_devel-pkg"
LIBS=(avutil avcodec avformat avfilter swscale swresample)

CROSS="$HAIKU/generated.x86_64/cross-tools-x86_64/bin"
TARGET=x86_64-unknown-haiku
REL="$HAIKU/generated.x86_64/objects/haiku/x86_64/release"
PKG="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package/package"
READELF="$CROSS/$TARGET-readelf"

die() { echo "ERROR: $*" >&2; exit 1; }
for tool in "$CROSS/$TARGET-gcc" "$READELF" "$PKG"; do
	[[ -x "$tool" ]] || die "missing $tool (build the Haiku tree first)"
done
command -v nasm > /dev/null || die "missing nasm"
[[ -f "$FFMPEG_VULKAN_HEADERS/vulkan/vulkan_core.h" ]] \
	|| die "missing Vulkan headers (run distro/vulkan/build-loader.sh first)"

fetch() {
	local url="$1" file="$2" sha="$3"
	if ! echo "$sha  $file" | sha256sum -c --status 2>/dev/null; then
		curl -fL --retry 3 -o "$file" "$url"
	fi
	echo "$sha  $file" | sha256sum -c --quiet - || die "wrong checksum: $file"
}

mkdir -p "$DL"
fetch "$FFMPEG_URL" "$DL/ffmpeg-$VER.tar.xz" "$FFMPEG_SHA"

# --- The libraries, base and devel in one tree, so that the links of
# develop/lib (../../lib/...) resolve. ---
rm -rf "$DEPROOT"
mkdir -p "$DEPROOT"
for entry in "${FFMPEG_DEPS[@]}"; do
	read -r base name sha <<< "$entry"
	fetch "$base/$name-x86_64.hpkg" "$DL/$name-x86_64.hpkg" "$sha"
	"$PKG" extract -C "$DEPROOT" "$DL/$name-x86_64.hpkg"
done
sed -i "s|^prefix=/packages/.*|prefix=$DEPROOT|" "$DEPROOT"/develop/lib/pkgconfig/*.pc
# There is no libiconv_devel. The header is the one in Haiku's own tree.
ln -s ../../lib/libiconv.so.2 "$DEPROOT/develop/lib/libiconv.so"
mkdir -p "$DEPROOT/iconv"
cp "$HAIKU/headers/libs/iconv/iconv.h" "$DEPROOT/iconv/"

# --- The compiler with the search paths. configure writes its command line
# into the libraries; this way no path of the build computer is in it. ---
rm -rf "$TOOLS"
mkdir -p "$TOOLS"
for tool in ar ranlib nm strip; do
	ln -s "$CROSS/$TARGET-$tool" "$TOOLS/$TARGET-$tool"
done
for tool in gcc g++; do
	cat > "$TOOLS/$TARGET-$tool" <<WRAP
#!/bin/sh
exec "$CROSS/$TARGET-$tool" "\$@" \\
	-idirafter "$DEPROOT/develop/headers" -idirafter "$DEPROOT/iconv" \\
	-idirafter "$FFMPEG_VULKAN_HEADERS" \\
	-ffile-prefix-map="$SRC=ffmpeg" -ffile-prefix-map="$DEPROOT=deps" \\
	-L"$REL/system/libroot" -L"$REL/kits" -L"$DEPROOT/develop/lib" \\
	-Wl,-rpath-link,"$DEPROOT/lib:$REL/kits:$REL/libs/bsd"
WRAP
	chmod +x "$TOOLS/$TARGET-$tool"
done
export PATH="$TOOLS:$PATH"
export PKG_CONFIG_LIBDIR="$DEPROOT/develop/lib/pkgconfig"
unset PKG_CONFIG_PATH || true

# --- FFmpeg ---
rm -rf "$SRC" "$BUILD" "$INSTALL"
mkdir -p "$BUILD"
tar -xJf "$DL/ffmpeg-$VER.tar.xz" -C "$FFMPEG_WORK"
for patch in "$HERE"/patches/*.patch; do
	patch -p1 --forward --batch -d "$SRC" < "$patch"
done

# perlin and codecview are under the LGPL themselves but use files under the
# GPL (perlin.c, qp_table.c), and configure does not notice; notices.py does.
#
# With --disable-autodetect, configure looks for iconv in the C library only,
# and goes on without a word when it is not there. So we name the library, and
# a function without a library stops the build (--no-undefined).
#
# The encoders on the graphics card stay out: a program that asks for "an
# H.264 encoder" would get one that no computer can run yet.
CONFIGURE=(
	--prefix=/boot/system
	--bindir=/boot/system/bin
	--datadir=/boot/system/data/r5_ffmpeg
	--incdir=/boot/system/develop/headers/r5_ffmpeg
	--libdir=/boot/system/develop/lib
	--shlibdir=/boot/system/lib
	--enable-cross-compile --cross-prefix=$TARGET- --target-os=haiku --arch=x86_64
	--pkg-config=pkg-config
	--build-suffix=_r5 --extra-version=R5
	--enable-shared --disable-static --enable-pic
	--disable-debug --disable-programs --disable-doc --disable-avdevice
	--disable-autodetect
	--enable-bzlib --enable-iconv --enable-lzma --enable-zlib
	--enable-libdav1d --enable-libgme --enable-libopenmpt --enable-libtheora
	--enable-libxml2 --enable-openssl
	--enable-vulkan
	--disable-encoder=av1_vulkan,ffv1_vulkan,h264_vulkan,hevc_vulkan,prores_ks_vulkan
	--disable-filter=codecview,perlin
	--extra-libs=-liconv --extra-ldsoflags=-Wl,--no-undefined
)
cd "$BUILD"
"$SRC/configure" "${CONFIGURE[@]}" > "$FFMPEG_WORK/configure.log" 2>&1 \
	|| { tail -20 "$FFMPEG_WORK/configure.log" "$BUILD/ffbuild/config.log" >&2; die configure; }

# What must be on, and the licence.
for want in CONFIG_BZLIB CONFIG_ICONV CONFIG_LZMA CONFIG_ZLIB CONFIG_LIBDAV1D CONFIG_LIBGME \
		CONFIG_LIBOPENMPT CONFIG_LIBTHEORA CONFIG_LIBXML2 CONFIG_OPENSSL CONFIG_VULKAN \
		CONFIG_NETWORK HAVE_X86ASM HAVE_AVX2_EXTERNAL HAVE_THREADS; do
	grep -q "^#define $want 1" config.h || die "$want is off"
done
for want in H264_VULKAN_HWACCEL HEVC_VULKAN_HWACCEL VP9_VULKAN_HWACCEL HTTPS_PROTOCOL \
		RTSP_DEMUXER HLS_DEMUXER DASH_DEMUXER LIBTHEORA_ENCODER; do
	grep -q "^#define CONFIG_$want 1" config_components.h || die "$want is off"
done
for unwanted in CONFIG_GPL CONFIG_VERSION3 CONFIG_NONFREE; do
	grep -q "^#define $unwanted 0" config.h || die "$unwanted is on"
done
grep -q '^#define FFMPEG_LICENSE "LGPL version 2.1 or later"' config.h || die "licence"

make -j"$(nproc)" > "$FFMPEG_WORK/make.log" 2>&1 \
	|| { grep -m20 -E 'error|Error' "$FFMPEG_WORK/make.log" >&2; die make; }
make DESTDIR="$INSTALL" install > "$FFMPEG_WORK/install.log" 2>&1 || die "make install"
INST="$INSTALL/boot/system"
# Stops when a file under the GPL was compiled in.
python3 "$HERE/notices.py" "$SRC" "$BUILD" > "$FFMPEG_WORK/notices.txt" || die "licences"

# --- Checks on what was built ---
# Exactly these, as in the "requires" below and in the package info of
# haiku_datatranslators.
expected="libbz2.so.1.0 libcrypto.so.3 libdav1d.so.7 libgme.so.0 libiconv.so.2 liblzma.so.5 \
libnetwork.so libopenmpt.so.0 libroot.so libssl.so.3 libtheoradec.so.1 libtheoraenc.so.1 \
libxml2.so.16 libz.so.1"
linked=""
major() { sed -n "s/^lib$1_VERSION_MAJOR=//p" "$BUILD/lib$1/lib$1.version"; }
version() { sed -n "s/^lib$1_VERSION=//p" "$BUILD/lib$1/lib$1.version"; }
for lib in "${LIBS[@]}"; do
	file="$INST/lib/lib${lib}_r5.so.$(version "$lib")"
	[[ -f "$file" ]] || die "expected $file"
	"$TOOLS/$TARGET-strip" --strip-unneeded "$file"
	dynamic="$("$READELF" -d "$file")"
	grep -q "SONAME.*\[lib${lib}_r5.so.$(major "$lib")\]" <<< "$dynamic" || die "soname of $lib"
	for needed in $(sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' <<< "$dynamic"); do
		[[ "$needed" == lib*_r5.so.* ]] || linked+="$needed"$'\n'
	done
	versions="$("$READELF" -V "$file")"
	grep -q "LIB${lib^^}_R5_$(major "$lib")" <<< "$versions" || die "symbol versions of $lib"
	if grep -aq -e '/home/' -e "$FFMPEG_WORK" "$file"; then
		die "a path of the build computer is in $lib"
	fi
done
linked="$(printf '%s' "$linked" | LC_ALL=C sort -u | paste -sd' ')"
[[ "$linked" == "$expected" ]] || die "linked with: $linked"

# --- Runtime package ---
rm -rf "$STAGE_RT" "$STAGE_DEV"
DOC="$STAGE_RT/documentation/packages/r5_ffmpeg"
mkdir -p "$STAGE_RT/lib" "$DOC"
# One file per library, under the name that programs ask for. With the usual
# link to a longer name, jam would copy the link and not the library.
for lib in "${LIBS[@]}"; do
	cp "$INST/lib/lib${lib}_r5.so.$(version "$lib")" "$STAGE_RT/lib/lib${lib}_r5.so.$(major "$lib")"
done
cp "$SRC/LICENSE.md" "$SRC/CREDITS" "$SRC/COPYING.LGPLv2.1" "$DOC/"
{
	cat <<'NOTICES'
FFmpeg is under the GNU Lesser General Public License, version 2.1 or later;
the text is in COPYING.LGPLv2.1. Some of its source files have a licence of
their own. Their notices are at the end of this file.

This software is based in part on the work of the Independent JPEG Group.
R5 did not change the files of that group; FFmpeg's changes are in them.

The libraries below are separate files from packages of their own. FFmpeg
opens them; no code of them is in these libraries.

  bzip2 (bzip2-1.0.6), dav1d (BSD-2-Clause), game_music_emu
  (LGPL-2.1-or-later), libiconv (LGPL-2.1-or-later), liblzma (0BSD),
  libopenmpt and libtheora (BSD-3-Clause), libxml2 (MIT), OpenSSL
  (Apache-2.0), zlib (Zlib), and at run time, when it is there, the Vulkan
  loader (Apache-2.0)

Notices in the source files of FFmpeg that are in these libraries:

NOTICES
	cat "$FFMPEG_WORK/notices.txt"
} > "$DOC/NOTICES.txt"
{
	echo "FFmpeg $VER: $FFMPEG_URL"
	echo "  sha256 $FFMPEG_SHA"
	echo "With the patches of distro/ffmpeg/patches in"
	echo "https://github.com/r5-operating-system/r5os. The archive, the patches and the"
	echo "recipe are in r5_ffmpeg-$VER-$REV-source.tar.xz at"
	echo "https://github.com/r5-operating-system/r5os/releases/tag/pkg-r5_ffmpeg-$VER-$REV"
	echo
	echo "configure ${CONFIGURE[*]}"
} > "$DOC/SOURCE.txt"
provides() {
	for lib in "${LIBS[@]}"; do
		echo "	$1:lib${lib}_r5 = $(version "$lib") compat >= $(major "$lib")"
	done
}
info() {
	cat <<INFO
name			$1
version			$VER-$REV
architecture		x86_64
summary			"$2"
description		"$3"
packager		"R5 Operating System <r5os@localhost>"
vendor			"R5 Operating System"
copyrights {
	"2000-2026 Fabrice Bellard and the FFmpeg developers"
}
licenses {
	"GNU LGPL v2.1"
}
urls {
	"https://ffmpeg.org/"
}
INFO
}
{
	info r5_ffmpeg "FFmpeg for the build of R5" "The part of FFmpeg $VER that R5 plays and saves sound and video with. The build of R5 puts these libraries in haiku_datatranslators, so nobody has to install this package."
	echo "provides {"
	echo "	r5_ffmpeg = $VER compat >= 8.1"
	provides lib
	echo "}"
	cat <<'INFO'
requires {
	haiku
	lib:libbz2
	lib:libcrypto >= 3
	lib:libdav1d >= 7
	lib:libgme
	lib:libiconv
	lib:liblzma
	lib:libopenmpt
	lib:libssl >= 3
	lib:libtheoradec
	lib:libtheoraenc
	lib:libxml2 >= 16
	lib:libz
}
INFO
} > "$STAGE_RT/.PackageInfo"

# --- Devel package. The headers have a folder of their own, so that this
# package too can stand next to ffmpeg8_devel. ---
mkdir -p "$STAGE_DEV/develop/headers" "$STAGE_DEV/develop/lib/pkgconfig"
cp -a "$INST/develop/headers/r5_ffmpeg" "$STAGE_DEV/develop/headers/"
for lib in "${LIBS[@]}"; do
	ln -s "../../lib/lib${lib}_r5.so.$(major "$lib")" "$STAGE_DEV/develop/lib/lib${lib}_r5.so"
	pc="$STAGE_DEV/develop/lib/pkgconfig/lib${lib}_r5.pc"
	# Private libraries are only for static linking, which we do not offer.
	sed -e '/^Libs.private/d' -e '/^Requires.private/d' "$(find "$INST" -name "lib${lib}_r5.pc")" > "$pc"
	if grep -q '/home/' "$pc"; then die "a path of the build computer is in $pc"; fi
done
{
	info r5_ffmpeg_devel "Headers of FFmpeg for R5's Media Kit" "The headers, link libraries and pkg-config files of r5_ffmpeg $VER."
	echo "provides {"
	echo "	r5_ffmpeg_devel = $VER compat >= 8.1"
	provides devel
	echo "}"
	printf 'requires {\n\tr5_ffmpeg == %s-%s base\n}\n' "$VER" "$REV"
} > "$STAGE_DEV/.PackageInfo"

# --- Source ---
NAME="r5_ffmpeg-$VER-$REV-source"
rm -rf "${FFMPEG_WORK:?}/$NAME"
mkdir -p "$FFMPEG_WORK/$NAME"
cp "$DL/ffmpeg-$VER.tar.xz" "$HERE"/*.sh "$HERE"/*.py "$FFMPEG_WORK/$NAME/"
cp -r "$HERE/patches" "$FFMPEG_WORK/$NAME/"

mkdir -p "$OUT_DIR"
rm -f "$OUT_DIR/r5_ffmpeg-$VER-$REV-x86_64.hpkg" "$OUT_DIR/r5_ffmpeg_devel-$VER-$REV-x86_64.hpkg"
"$PKG" create -q -C "$STAGE_RT" "$OUT_DIR/r5_ffmpeg-$VER-$REV-x86_64.hpkg"
"$PKG" create -q -C "$STAGE_DEV" "$OUT_DIR/r5_ffmpeg_devel-$VER-$REV-x86_64.hpkg"
tar -C "$FFMPEG_WORK" --sort=name --owner=0 --group=0 --mtime=2026-01-01 -cJf "$OUT_DIR/$NAME.tar.xz" "$NAME"
sha256sum "$OUT_DIR"/r5_ffmpeg*"$VER-$REV"*
