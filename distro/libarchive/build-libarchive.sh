#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Cross-build libarchive 3.8.11 for R5 (#4972) and pack three packages:
#   libarchive        /system/lib/libarchive.so.13, both images
#   libarchive_tools  bsdtar, bsdcpio, bsdcat, bsdunzip, regular image
#   libarchive_devel  archive.h, archive_entry.h, libarchive.so, regular image
#
# Formats: tar family (gzip, bzip2, xz, zstd, lz4), 7z, cab, rar (read only,
# libarchive's own reader, no unRAR code). Linked shared: zlib, bzip2,
# liblzma (xz_utils), zstd, the HaikuPorts packages the image already uses.
# lz4 1.11.1 is built in, only its BSD-2-Clause lib/ (lz4.c, lz4hc.c), with
# hidden symbols. No crypto, iconv, libxml2, expat, libb2, lzo2 or pcre
# (owner, 7 Dec 2026). License report: docs/LICENSING.md, "libarchive".
#
# Run in WSL after a Haiku build (it needs the cross tools, libroot and
# libbsd from the tree). Output: distro/packages/x86_64. Publishing follows
# distro/packages/README.md and needs the owner's OK.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
HAIKU=/home/nickr/r5os/haiku
MESAROOT=/home/nickr/r5os/mesa-build
SRCROOT=/home/nickr/r5os/libarchive-build

VER=3.8.11
REV=1
SOVER=13
LIBVER=13.8.11
TARBALL="$SRCROOT/libarchive-${VER}.tar.xz"
URL="https://github.com/libarchive/libarchive/releases/download/v${VER}/libarchive-${VER}.tar.xz"
SHA=a3dc0872b1b39da34dc18ef1b944f0f11ffd37425d70ae04be679279f1cf43d2

LZ4_VER=1.11.1
LZ4_TARBALL="$SRCROOT/lz4-${LZ4_VER}.tar.gz"
LZ4_URL="https://github.com/lz4/lz4/releases/download/v${LZ4_VER}/lz4-${LZ4_VER}.tar.gz"
LZ4_SHA=683fed08a844ad012196381e40badf80c0bbe4962959761416d41c9e67d77ec7

# Build inputs: the same HaikuPorts files the image installs. bzip2, xz_utils
# and zlib from Haiku's build-packages pin; zstd 1.5.7 from HaikuPorts
# current, the hashes scripts/pin-mesa-packages.sh pins.
HP_BUILD=https://eu.hpkg.haiku-os.org/haikuports/master/build-packages/packages
HP_CURRENT=https://eu.hpkg.haiku-os.org/haikuports/master/x86_64/current/packages
DEPS=(
	"$HP_BUILD bzip2-1.0.8-3-x86_64.hpkg 155cfee9c39192b64b9900636d56d78017e4c1425e9e78fc3ae797e5f5a75b4f"
	"$HP_BUILD bzip2_devel-1.0.8-3-x86_64.hpkg 513c9235795a9276e1fc1f9b19ac237a4e0b8540fcae5c11adb75415e9a784a4"
	"$HP_BUILD xz_utils-5.8.3-1-x86_64.hpkg 9958f4d4b7e7c5eb2fe3b146dd42be49728336e138c78098ee9451f29b2fb940"
	"$HP_BUILD xz_utils_devel-5.8.3-1-x86_64.hpkg 0c722d1fc0c667d2c0b958bf254abecbaf2eeb60328d1e57f89a989e34bad9cb"
	"$HP_BUILD zlib-1.3.2-1-x86_64.hpkg daaa0f4edf8759d4b03063da93c095708d4a687815a2bdfcad17cfd852fccd98"
	"$HP_BUILD zlib_devel-1.3.2-1-x86_64.hpkg 813a8bd1f934bee607936f0028d67f14c8c939da6447a351430c67ea66df7901"
	"$HP_CURRENT zstd-1.5.7-1-x86_64.hpkg f20c71bce2961502d021e2ae5b95c994d343346b5b89bdc6eb6da0ed1df032ea"
	"$HP_CURRENT zstd_devel-1.5.7-1-x86_64.hpkg e3c76f26b7e97333c50af470deb61b2e14eaf6032dd63b547c4f3c672fc86782"
)

PRISTINE="$SRCROOT/libarchive-${VER}"
LZ4_SRC="$SRCROOT/lz4-${LZ4_VER}"
DEPROOT="$SRCROOT/deps"
LZ4_OUT="$SRCROOT/lz4-static"
WORK="$SRCROOT/build"
INSTALL_PREFIX="$SRCROOT/install"
STAGE_RT="$SRCROOT/libarchive-pkg"
STAGE_TOOLS="$SRCROOT/libarchive_tools-pkg"
STAGE_DEV="$SRCROOT/libarchive_devel-pkg"
OUT_DIR="$ROOT/distro/packages/x86_64"
OUT_RT="$OUT_DIR/libarchive-${VER}-${REV}-x86_64.hpkg"
OUT_TOOLS="$OUT_DIR/libarchive_tools-${VER}-${REV}-x86_64.hpkg"
OUT_DEV="$OUT_DIR/libarchive_devel-${VER}-${REV}-x86_64.hpkg"

CROSS="$HAIKU/generated.x86_64/cross-tools-x86_64/bin"
CC="$CROSS/x86_64-unknown-haiku-gcc"
AR="$CROSS/x86_64-unknown-haiku-ar"
STRIP="$CROSS/x86_64-unknown-haiku-strip"
READELF="$CROSS/x86_64-unknown-haiku-readelf"
NM="$CROSS/x86_64-unknown-haiku-nm"
SYSROOT="$HAIKU/generated.x86_64/cross-tools-x86_64/sysroot"
REL="$HAIKU/generated.x86_64/objects/haiku/x86_64/release"
PKG="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package/package"

CMAKE_HOST="$MESAROOT/cmake-3.31.8-linux-x86_64/bin/cmake"
if [[ ! -x "$CMAKE_HOST" ]]; then
	echo "ERROR: missing $CMAKE_HOST (run distro/vulkan/build-loader.sh first)" >&2
	exit 1
fi
for tool in "$CC" "$AR" "$STRIP" "$READELF" "$NM" "$PKG"; do
	if [[ ! -x "$tool" ]]; then
		echo "ERROR: missing $tool (build the Haiku tree first)" >&2
		exit 1
	fi
done
export PATH="$MESAROOT/cmake-3.31.8-linux-x86_64/bin:$MESAROOT:$PATH"

fetch() {
	local url="$1" file="$2" sha="$3"
	if ! echo "$sha  $file" | sha256sum -c --status 2>/dev/null; then
		curl -fL --retry 3 -o "$file" "$url"
	fi
	echo "$sha  $file" | sha256sum -c -
}

mkdir -p "$SRCROOT" "$DEPROOT/hpkg"
fetch "$URL" "$TARBALL" "$SHA"
fetch "$LZ4_URL" "$LZ4_TARBALL" "$LZ4_SHA"
[[ -f "$PRISTINE/CMakeLists.txt" ]] || tar -xJf "$TARBALL" -C "$SRCROOT"
[[ -f "$LZ4_SRC/lib/lz4.c" ]] || tar -xzf "$LZ4_TARBALL" -C "$SRCROOT"

# --- HaikuPorts build inputs: base and devel unpacked into one tree, so the
# develop/lib symlinks (../../lib/...) resolve. ---
rm -rf "$DEPROOT/root"
mkdir -p "$DEPROOT/root"
for entry in "${DEPS[@]}"; do
	read -r base file sha <<< "$entry"
	fetch "$base/$file" "$DEPROOT/hpkg/$file" "$sha"
	"$PKG" extract -C "$DEPROOT/root" "$DEPROOT/hpkg/$file"
done
DEPINC="$DEPROOT/root/develop/headers"
DEPLIB="$DEPROOT/root/develop/lib"
for need in zlib.h bzlib.h lzma.h zstd.h; do
	[[ -f "$DEPINC/$need" ]] || { echo "ERROR: $need missing in $DEPINC" >&2; exit 1; }
done
for need in libz.so libbz2.so liblzma.so libzstd.so; do
	[[ -e "$DEPLIB/$need" ]] || { echo "ERROR: $need missing in $DEPLIB" >&2; exit 1; }
done

# --- lz4: lib/ only (BSD-2-Clause), static and position independent, every
# symbol hidden so libarchive.so does not export LZ4_*. ---
rm -rf "$LZ4_OUT"
mkdir -p "$LZ4_OUT/include" "$LZ4_OUT/obj"
for src in lz4 lz4hc; do
	"$CC" -O2 -fPIC -fvisibility=hidden -DLZ4LIB_VISIBILITY= -DNDEBUG \
		-fmacro-prefix-map="$LZ4_SRC/"= \
		-c "$LZ4_SRC/lib/$src.c" -o "$LZ4_OUT/obj/$src.o"
done
"$AR" rcs "$LZ4_OUT/liblz4.a" "$LZ4_OUT/obj/lz4.o" "$LZ4_OUT/obj/lz4hc.o"
cp -f "$LZ4_SRC/lib/lz4.h" "$LZ4_SRC/lib/lz4hc.h" "$LZ4_OUT/include/"

# --- libarchive ---
rm -rf "$WORK" "$INSTALL_PREFIX"
mkdir -p "$WORK"
cat > "$WORK/haiku-toolchain.cmake" <<EOF
set(CMAKE_SYSTEM_NAME Haiku)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER $CC)
set(CMAKE_SYSROOT $SYSROOT)
set(CMAKE_FIND_ROOT_PATH $SYSROOT $DEPROOT/root $LZ4_OUT)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(CMAKE_C_FLAGS_INIT "-fmacro-prefix-map=$PRISTINE/= -fdebug-prefix-map=$PRISTINE/=")
# libbsd on every link, the CMake form of HaikuPorts' LDFLAGS=-lbsd. Haiku's
# bsd headers declare readpassphrase, arc4random_buf, explicit_bzero,
# closefrom, close_range and lutimes by default, but libarchive's function
# checks do not link libbsd (its Haiku block pops the check state again), so
# they came out "missing" and passphrase.c defined a static readpassphrase
# that clashes with the header (lead build of 7 Dec 2026). The toolchain file
# is read again for each check, so the checks link libbsd too.
set(CMAKE_C_STANDARD_LIBRARIES "-lbsd")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-L$REL/system/libroot -L$REL/libs/bsd -L$DEPLIB")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-L$REL/system/libroot -L$REL/libs/bsd -L$DEPLIB")
EOF

cmake -S "$PRISTINE" -B "$WORK" -G Ninja \
	-DCMAKE_TOOLCHAIN_FILE="$WORK/haiku-toolchain.cmake" \
	-DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_INSTALL_PREFIX=/boot/system \
	-DCMAKE_INSTALL_LIBDIR=lib \
	-DCMAKE_INSTALL_BINDIR=bin \
	-DCMAKE_SKIP_RPATH=ON \
	-DBUILD_SHARED_LIBS=ON \
	-DENABLE_WERROR=OFF \
	-DENABLE_TEST=OFF \
	-DENABLE_COVERAGE=OFF \
	-DENABLE_ZLIB=ON -DZLIB_INCLUDE_DIR="$DEPINC" -DZLIB_LIBRARY="$DEPLIB/libz.so" \
	-DENABLE_BZip2=ON -DBZIP2_INCLUDE_DIR="$DEPINC" -DBZIP2_LIBRARY_RELEASE="$DEPLIB/libbz2.so" \
	-DENABLE_LZMA=ON -DLIBLZMA_INCLUDE_DIR="$DEPINC" -DLIBLZMA_LIBRARY="$DEPLIB/liblzma.so" \
	-DLIBLZMA_LIBRARY_RELEASE="$DEPLIB/liblzma.so" \
	-DENABLE_ZSTD=ON -DZSTD_INCLUDE_DIR="$DEPINC" -DZSTD_LIBRARY="$DEPLIB/libzstd.so" \
	-DENABLE_LZ4=ON -DLZ4_INCLUDE_DIR="$LZ4_OUT/include" -DLZ4_LIBRARY="$LZ4_OUT/liblz4.a" \
	-DENABLE_OPENSSL=OFF -DENABLE_MBEDTLS=OFF -DENABLE_NETTLE=OFF -DENABLE_MD=OFF \
	-DENABLE_CNG=OFF -DENABLE_LIBB2=OFF -DENABLE_LZO=OFF \
	-DENABLE_LIBXML2=OFF -DENABLE_EXPAT=OFF -DENABLE_BSDXML=OFF -DENABLE_WIN32_XMLLITE=OFF \
	-DENABLE_PCREPOSIX=OFF -DENABLE_PCRE2POSIX=OFF \
	-DENABLE_ICONV=OFF -DENABLE_XATTR=OFF -DENABLE_ACL=OFF \
	-DENABLE_TAR=ON -DENABLE_TAR_SHARED=ON \
	-DENABLE_CPIO=ON -DENABLE_CPIO_SHARED=ON \
	-DENABLE_CAT=ON -DENABLE_CAT_SHARED=ON \
	-DENABLE_UNZIP=ON -DENABLE_UNZIP_SHARED=ON \
	-DENABLE_INSTALL=ON

# Each library we chose must be found; one that is off must stay off
# (config.h of the build directory, written from build/cmake/config.h.in).
# The second line: functions Haiku has in libroot or libbsd and declares in
# its headers. A check that misses one makes libarchive define its own copy,
# which clashes with the header (readpassphrase) or replaces the system one.
for want in HAVE_ZLIB_H HAVE_BZLIB_H HAVE_LZMA_H HAVE_ZSTD_H HAVE_LZ4_H HAVE_LZ4HC_H \
		HAVE_READPASSPHRASE HAVE_READPASSPHRASE_H HAVE_ARC4RANDOM_BUF HAVE_EXPLICIT_BZERO \
		HAVE_CLOSEFROM HAVE_CLOSE_RANGE HAVE_LUTIMES HAVE_FUTIMENS HAVE_UTIMENSAT \
		HAVE_GETLINE HAVE_FNMATCH; do
	grep -q "^#define $want 1" "$WORK/config.h" \
		|| { echo "ERROR: $want missing in config.h" >&2; exit 1; }
done
for unwanted in HAVE_LIBCRYPTO HAVE_OPENSSL_EVP_H HAVE_LIBNETTLE HAVE_LIBMBEDCRYPTO \
		HAVE_ICONV HAVE_ICONV_H HAVE_LIBXML2 HAVE_LIBXML_XMLREADER_H HAVE_LIBEXPAT \
		HAVE_EXPAT_H HAVE_LIBLZO2 HAVE_LZO_LZOCONF_H HAVE_LIBB2 HAVE_BLAKE2_H \
		HAVE_PCREPOSIX_H HAVE_PCRE2POSIX_H; do
	if grep -q "^#define $unwanted 1" "$WORK/config.h"; then
		echo "ERROR: $unwanted is on in config.h" >&2
		exit 1
	fi
done

ninja -C "$WORK"
DESTDIR="$INSTALL_PREFIX" ninja -C "$WORK" install
ROOTDIR="$INSTALL_PREFIX/boot/system"

LIBSO="$ROOTDIR/lib/libarchive.so.$LIBVER"
[[ -f "$LIBSO" ]] || { echo "ERROR: expected $LIBSO" >&2; ls -la "$ROOTDIR/lib" >&2; exit 1; }
TOOLS=(bsdtar bsdcpio bsdcat bsdunzip)
"$STRIP" --strip-unneeded "$LIBSO"
for tool in "${TOOLS[@]}"; do
	[[ -f "$ROOTDIR/bin/$tool" ]] || { echo "ERROR: $tool not built" >&2; exit 1; }
	"$STRIP" "$ROOTDIR/bin/$tool"
done

# --- Checks on what was built ---
if grep -aq "/home/" "$LIBSO" "${TOOLS[@]/#/$ROOTDIR/bin/}"; then
	echo "ERROR: host build path leaked into the binaries" >&2
	exit 1
fi
needed="$("$READELF" -d "$LIBSO" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | sort | tr '\n' ' ')"
echo "libarchive NEEDED: $needed"
for lib in $needed; do
	case "$lib" in
		libz.so.1|libbz2.so.1.0|liblzma.so.5|libzstd.so.1|libroot.so|libbsd.so|libgcc_s.so.1) ;;
		*) echo "ERROR: unexpected NEEDED $lib" >&2; exit 1 ;;
	esac
done
for lib in libz.so.1 libbz2.so.1.0 liblzma.so.5 libzstd.so.1; do
	grep -q "$lib" <<< "$needed" || { echo "ERROR: $lib not linked" >&2; exit 1; }
done
# Outputs are read into variables first: with pipefail, grep -q closing a
# pipe early could turn a match into a failure.
dynamic="$("$READELF" -d "$LIBSO")"
if ! grep -q "SONAME.*\[libarchive.so.$SOVER\]" <<< "$dynamic"; then
	echo "ERROR: soname is not libarchive.so.$SOVER" >&2
	exit 1
fi
exported="$("$NM" -D --defined-only "$LIBSO")"
if grep -Eq ' (LZ4|XXH)' <<< "$exported"; then
	echo "ERROR: libarchive.so exports lz4 symbols" >&2
	exit 1
fi
for tool in "${TOOLS[@]}"; do
	dynamic="$("$READELF" -d "$ROOTDIR/bin/$tool")"
	grep -q "NEEDED.*\[libarchive.so.$SOVER\]" <<< "$dynamic" \
		|| { echo "ERROR: $tool does not use the shared libarchive" >&2; exit 1; }
done

# --- Notices: every comment block with a copyright or licence statement in
# the source files of the built parts, unmodified, grouped by identical
# text. Written into the package beside the full licence texts. ---
NOTICES="$SRCROOT/NOTICES.txt"
python3 - "$PRISTINE" "$LZ4_SRC" "$NOTICES" "$VER" "$LZ4_VER" <<'PY'
import pathlib, re, sys
la, lz4, out, ver, lz4ver = sys.argv[1:6]
la, lz4 = pathlib.Path(la), pathlib.Path(lz4)
files = []
for sub in ("libarchive", "tar", "cpio", "cat", "unzip", "libarchive_fe"):
    files += sorted(p for p in (la / sub).glob("*.[ch]"))
files += [lz4 / "lib" / n for n in ("lz4.c", "lz4.h", "lz4hc.c", "lz4hc.h")]
key = re.compile(r"copyright|public domain|licen[cs]e|redistribution", re.I)
groups = {}
for path in files:
    text = path.read_text(encoding="utf-8", errors="replace")
    for block in re.findall(r"/\*.*?\*/", text, re.S):
        if key.search(block):
            name = path.relative_to(path.parents[1]).as_posix()
            groups.setdefault(block.strip(), []).append(name)
with open(out, "w", encoding="utf-8") as f:
    f.write("Notices of libarchive %s and lz4 %s (lib/ only), as shipped by R5.\n"
            "Each block is copied unmodified from the source files listed above it.\n"
            "Full licence texts: /boot/system/data/licenses/libarchive and lz4.\n\n" % (ver, lz4ver))
    for block, names in groups.items():
        f.write("=" * 72 + "\n")
        f.write("Files: " + ", ".join(sorted(set(names))) + "\n\n")
        f.write(block + "\n\n")
print("notices: %d blocks from %d files" % (len(groups), len(files)))
PY

# --- Runtime package: libarchive ---
rm -rf "$STAGE_RT"
mkdir -p "$STAGE_RT/lib" "$STAGE_RT/data/licenses" "$STAGE_RT/documentation/packages/libarchive"
cp -a "$LIBSO" "$STAGE_RT/lib/"
ln -sf "libarchive.so.$LIBVER" "$STAGE_RT/lib/libarchive.so.$SOVER"
cp -f "$PRISTINE/COPYING" "$STAGE_RT/data/licenses/libarchive"
cp -f "$LZ4_SRC/lib/LICENSE" "$STAGE_RT/data/licenses/lz4"
cp -f "$NOTICES" "$STAGE_RT/documentation/packages/libarchive/NOTICES.txt"
cat > "$STAGE_RT/documentation/packages/libarchive/SOURCE.txt" <<EOF
libarchive ${VER}: ${URL}
  sha256 ${SHA}
lz4 ${LZ4_VER} (lib/ only): ${LZ4_URL}
  sha256 ${LZ4_SHA}
Unmodified. Recipe: distro/libarchive/build-libarchive.sh in
https://github.com/r5-operating-system/r5os
EOF
cat > "$STAGE_RT/.PackageInfo" <<EOF
name			libarchive
version			${VER}-${REV}
architecture		x86_64
summary			"Library for reading and writing archives"
description		"libarchive ${VER}, built by R5 for the Archive Kit: tar (gzip, bzip2, xz, zstd, lz4), 7z, cab, rar (read only) and more. lz4 ${LZ4_VER} is built in."
packager		"R5OS <r5os@localhost>"
vendor			"R5OS"
copyrights {
	"2003-2018 Tim Kientzle"
	"2011-2020 Yann Collet"
}
licenses {
	"libarchive"
	"lz4"
}
provides {
	libarchive = ${VER} compat >= 3.0
	lib:libarchive = ${LIBVER} compat >= ${SOVER}
}
requires {
	haiku
	lib:libbz2
	lib:liblzma
	lib:libz
	lib:libzstd
}
EOF

# --- Tools package: libarchive_tools ---
rm -rf "$STAGE_TOOLS"
mkdir -p "$STAGE_TOOLS/bin" "$STAGE_TOOLS/data/licenses"
# Each package carries the licence file it names (package create refuses a
# licence that is not in the package; lead build 2, 7 Dec 2026).
cp -f "$PRISTINE/COPYING" "$STAGE_TOOLS/data/licenses/libarchive"
for tool in "${TOOLS[@]}"; do
	cp -a "$ROOTDIR/bin/$tool" "$STAGE_TOOLS/bin/"
done
if [[ -d "$ROOTDIR/share/man/man1" ]]; then
	mkdir -p "$STAGE_TOOLS/documentation/man/man1"
	cp -a "$ROOTDIR/share/man/man1/." "$STAGE_TOOLS/documentation/man/man1/"
fi
cat > "$STAGE_TOOLS/.PackageInfo" <<EOF
name			libarchive_tools
version			${VER}-${REV}
architecture		x86_64
summary			"bsdtar, bsdcpio, bsdcat and bsdunzip"
description		"The command line programs of libarchive ${VER}."
packager		"R5OS <r5os@localhost>"
vendor			"R5OS"
copyrights {
	"2003-2018 Tim Kientzle"
}
licenses {
	"libarchive"
}
provides {
	libarchive_tools = ${VER} compat >= 3.0
	cmd:bsdcat = ${VER} compat >= 3.0
	cmd:bsdcpio = ${VER} compat >= 3.0
	cmd:bsdtar = ${VER} compat >= 3.0
	cmd:bsdunzip = ${VER} compat >= 3.0
}
requires {
	haiku
	libarchive == ${VER}-${REV} base
}
EOF

# --- Devel package: libarchive_devel ---
rm -rf "$STAGE_DEV"
mkdir -p "$STAGE_DEV/develop/headers" "$STAGE_DEV/develop/lib/pkgconfig" "$STAGE_DEV/data/licenses"
cp -f "$PRISTINE/COPYING" "$STAGE_DEV/data/licenses/libarchive"
cp -a "$ROOTDIR/include/archive.h" "$ROOTDIR/include/archive_entry.h" "$STAGE_DEV/develop/headers/"
ln -sf "../../lib/libarchive.so.$LIBVER" "$STAGE_DEV/develop/lib/libarchive.so"
PC="$STAGE_DEV/develop/lib/pkgconfig/libarchive.pc"
cp -a "$ROOTDIR/lib/pkgconfig/libarchive.pc" "$PC"
sed -i -e 's|^libdir=.*|libdir=${prefix}/develop/lib|' \
	-e 's|^includedir=.*|includedir=${prefix}/develop/headers|' \
	-e 's| -llz4||' "$PC"
if grep -q '/home/' "$PC"; then
	echo "ERROR: host build path in libarchive.pc" >&2
	exit 1
fi
if [[ -d "$ROOTDIR/share/man/man3" ]]; then
	mkdir -p "$STAGE_DEV/documentation/man/man3"
	cp -a "$ROOTDIR/share/man/man3/." "$STAGE_DEV/documentation/man/man3/"
fi
cat > "$STAGE_DEV/.PackageInfo" <<EOF
name			libarchive_devel
version			${VER}-${REV}
architecture		x86_64
summary			"Headers of libarchive"
description		"archive.h, archive_entry.h, the link library and pkg-config file of libarchive ${VER}."
packager		"R5OS <r5os@localhost>"
vendor			"R5OS"
copyrights {
	"2003-2018 Tim Kientzle"
}
licenses {
	"libarchive"
}
provides {
	libarchive_devel = ${VER} compat >= 3.0
	devel:libarchive = ${LIBVER} compat >= ${SOVER}
}
requires {
	libarchive == ${VER}-${REV} base
}
EOF

# Check each stage against its .PackageInfo before package create: every
# licence it names is in data/licenses, every cmd: it provides is in bin,
# and the devel link points at the library the base package ships.
for stage in "$STAGE_RT" "$STAGE_TOOLS" "$STAGE_DEV"; do
	lics=$(sed -n '/^licenses {/,/^}/p' "$stage/.PackageInfo" | sed -n 's/^\t"\(.*\)"$/\1/p')
	for lic in $lics; do
		if [[ ! -s "$stage/data/licenses/$lic" ]]; then
			echo "ERROR: $(basename "$stage") names licence $lic but has no data/licenses/$lic" >&2
			exit 1
		fi
	done
	cmds=$(sed -n 's/^\tcmd:\([a-z0-9_]*\) .*/\1/p' "$stage/.PackageInfo")
	for cmd in $cmds; do
		if [[ ! -x "$stage/bin/$cmd" ]]; then
			echo "ERROR: $(basename "$stage") provides cmd:$cmd but has no bin/$cmd" >&2
			exit 1
		fi
	done
done
if [[ ! -e "$STAGE_RT/lib/$(readlink "$STAGE_DEV/develop/lib/libarchive.so" | sed 's|^\.\./\.\./lib/||')" ]]; then
	echo "ERROR: develop/lib/libarchive.so does not point at the shipped library" >&2
	exit 1
fi
for h in archive.h archive_entry.h; do
	[[ -s "$STAGE_DEV/develop/headers/$h" ]] || { echo "ERROR: missing header $h" >&2; exit 1; }
done

mkdir -p "$OUT_DIR"
rm -f "$OUT_RT" "$OUT_TOOLS" "$OUT_DEV"
"$PKG" create -C "$STAGE_RT" "$OUT_RT"
"$PKG" create -C "$STAGE_TOOLS" "$OUT_TOOLS"
"$PKG" create -C "$STAGE_DEV" "$OUT_DEV"
echo "created $OUT_RT"
echo "created $OUT_TOOLS"
echo "created $OUT_DEV"
sha256sum "$OUT_RT" "$OUT_TOOLS" "$OUT_DEV"
