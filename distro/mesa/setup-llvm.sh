#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# LLVM for Mesa, from the HaikuPorts packages (#5248). Run in WSL before
# build-radv.sh. It
#   1. fetches llvm23 (headers, link libraries) and llvm23_libs (libLLVM)
#      and checks their sha256,
#   2. unpacks both into mesa-build/llvm-<version>, apart from the old
#      LLVM in mesa-build/sysroot,
#   3. installs distro/mesa/llvm-config.py as mesa-build/bin/llvm-config,
#   4. packs llvm23_runtime: only libLLVM.so.23.1, like llvm21_runtime, so it
#      does not clash with another LLVM's liblto or libremarks.
#
# llvm23_libs asks for libstdc++ >= 6.0.34 (the GCC of the HaikuPorts
# builder). libLLVM.so.23.1 itself needs GLIBCXX_3.4.30 at most, which the
# image's gcc_syslibs 13.3.0 (libstdc++ 6.0.32) has (objdump -T, 11 Dec 2026).
# llvm23_runtime therefore asks only for what the library uses.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
BUILD=/home/nickr/r5os/mesa-build
HAIKU=/home/nickr/r5os/haiku
PKG="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package/package"
URL=https://eu.hpkg.haiku-os.org/haikuports/master/x86_64/current/packages

MAJOR=23
VERSION=23.1.6
DEVEL=llvm23-23.1.6-3-x86_64.hpkg
DEVEL_SHA=2c0b14fd841c7acd256f2cc12af49e080c9891fbf349f4355a1cb6f41e394823
LIBS=llvm23_libs-23.1.6-3-x86_64.hpkg
LIBS_SHA=2c92ecbd53c7c6a0ef95d6564c995e7228be6ea048480f52ab1e1eed9624749a
RUNTIME=llvm23_runtime-23.1.6-1-x86_64.hpkg
PREFIX="$BUILD/llvm-$VERSION"

fetch() {
	local file="$1" sha="$2"
	mkdir -p "$BUILD/hpkgs"
	if [[ ! -f "$BUILD/hpkgs/$file" ]]; then
		curl -fsSL --retry 3 -o "$BUILD/hpkgs/$file.tmp" "$URL/$file"
		mv "$BUILD/hpkgs/$file.tmp" "$BUILD/hpkgs/$file"
	fi
	echo "$sha  $BUILD/hpkgs/$file" | sha256sum -c -
}

fetch "$DEVEL" "$DEVEL_SHA"
fetch "$LIBS" "$LIBS_SHA"

# The LLVM 21 files that were unpacked into mesa-build/sysroot would come
# first through other -I and -L paths there. Move them aside once; moving
# them back is the rollback.
old="$BUILD/sysroot/develop"
aside="$BUILD/llvm-from-sysroot"
if [[ -d "$old/headers/llvm" ]]; then
	mkdir -p "$aside/headers" "$aside/lib"
	mv "$old/headers/llvm" "$old/headers/llvm-c" "$aside/headers/"
	find "$old/lib" -maxdepth 1 -name "libLLVM*" -exec mv -t "$aside/lib/" {} +
	if [[ -d "$old/lib/cmake/llvm" ]]; then
		mkdir -p "$aside/lib/cmake"
		mv "$old/lib/cmake/llvm" "$aside/lib/cmake/"
	fi
	echo "moved the old LLVM files from $old to $aside"
fi

rm -rf "$PREFIX"
mkdir -p "$PREFIX"
"$PKG" extract -C "$PREFIX" "$BUILD/hpkgs/$DEVEL"
"$PKG" extract -C "$PREFIX" "$BUILD/hpkgs/$LIBS"
test -f "$PREFIX/lib/libLLVM.so.$MAJOR.1"
test -f "$PREFIX/develop/headers/llvm/Config/llvm-config.h"

mkdir -p "$BUILD/bin"
if [[ -f "$BUILD/bin/llvm-config" ]] && ! grep -q "llvm-$VERSION" "$BUILD/bin/llvm-config"; then
	cp -f "$BUILD/bin/llvm-config" "$BUILD/bin/llvm-config.previous"
fi
sed -e "s|@VERSION@|$VERSION|" -e "s|@PREFIX@|$PREFIX|" \
	"$ROOT/distro/mesa/llvm-config.py" | tr -d '\r' > "$BUILD/bin/llvm-config"
chmod +x "$BUILD/bin/llvm-config"
test "$("$BUILD/bin/llvm-config" --version)" = "$VERSION"

stage=/tmp/r5-llvm-runtime
rm -rf "$stage"
mkdir -p "$stage/lib" "$stage/data/licenses"
cp -a "$PREFIX/lib/libLLVM.so.$MAJOR.1" "$stage/lib/"
cp -a "$PREFIX/data/licenses/." "$stage/data/licenses/"
cat > "$stage/.PackageInfo" <<EOF
name			llvm${MAJOR}_runtime
version			$VERSION-1
architecture		x86_64
summary			"LLVM $MAJOR shared library for Mesa"
description		"Only libLLVM.so.$MAJOR.1. Does not provide liblto or libremarks, so it can sit beside another LLVM's libs. Repacked from HaikuPorts $LIBS."
packager		"R5OS <r5os@localhost>"
vendor			"R5OS"
copyrights		"2003-2026 University of Illinois at Urbana-Champaign"
licenses		"Apache v2 with LLVM Exception"
provides {
	llvm${MAJOR}_runtime = $VERSION
	lib:libllvm_$MAJOR = $VERSION compat >= $MAJOR
}
requires {
	haiku >= r1~beta5_hrev57937_111-1
	lib:libz >= 1.3.1
}
EOF
mkdir -p "$ROOT/distro/packages/x86_64"
rm -f "$ROOT/distro/packages/x86_64/$RUNTIME"
"$PKG" create -C "$stage" "$ROOT/distro/packages/x86_64/$RUNTIME"
echo "created $ROOT/distro/packages/x86_64/$RUNTIME"
echo "llvm-config $("$BUILD/bin/llvm-config" --version) in $PREFIX"
