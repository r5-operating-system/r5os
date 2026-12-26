#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Build LibreSprite for R5: LibreSprite with patches/r5.patch and the files
# in src/. What is different and why: README.md beside this script. Licences:
# docs/LICENSING.md, "LibreSprite".
#
# The archives, the way they fit together and the package text come from
# HaikuPorts' libresprite-1.1~git recipe (MIT, see libresprite.ref).
#
# Run in WSL after a Haiku build. Output: distro/packages/x86_64/libresprite-
# <ver>-<rev>-x86_64.hpkg and, beside it, the source archives. Publishing
# follows distro/packages/README.md and needs the owner's OK.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
HAIKU=${HAIKU:-$HOME/r5os/haiku}
MESAROOT=${MESAROOT:-$HOME/r5os/mesa-build}
SRCROOT=${SRCROOT:-$HOME/r5os/libresprite-build}
OUT_DIR=${OUT_DIR:-$ROOT/distro/packages/x86_64}

# shellcheck source=distro/ports/libresprite/libresprite.ref
. <(tr -d '\r' < "$HERE/libresprite.ref")
# shellcheck source=scripts/r5-packages.sh
. "$ROOT/scripts/r5-packages.sh"

# Above HaikuPorts' 1.1~git-7. Without the "~", which GitHub does not allow in
# the name of a release.
VER=${LIBRESPRITE_VERSION}.r5.1
REV=1
HAIKU_REQUIRES='haiku >= r1~beta6_r5_10121'

GEN="$HAIKU/generated.x86_64"
CROSS="$GEN/cross-tools-x86_64"
CC="$CROSS/bin/x86_64-unknown-haiku-gcc"
CXX="$CROSS/bin/x86_64-unknown-haiku-g++"
STRIP="$CROSS/bin/x86_64-unknown-haiku-strip"
READELF="$CROSS/bin/x86_64-unknown-haiku-readelf"
TOOLS="$GEN/objects/linux/x86_64/release/tools"
PKG="$TOOLS/package/package"
RC="$TOOLS/rc/rc"
XRES="$TOOLS/xres"
MIMESET="$TOOLS/mimeset"
MIMEDB="$GEN/objects/common/data/mime_db/mime_db"
REL="$GEN/objects/haiku/x86_64/release"
CMAKE="$MESAROOT/cmake-3.31.8-linux-x86_64/bin/cmake"
NINJA="$MESAROOT/ninja"
export LD_LIBRARY_PATH="$GEN/objects/linux/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in "$CC" "$CXX" "$STRIP" "$READELF" "$PKG" "$RC" "$XRES" "$MIMESET" \
		"$CMAKE" "$NINJA"; do
	[[ -x "$tool" ]] || { echo "ERROR: missing $tool" >&2; exit 1; }
done

DOWNLOADS="$SRCROOT/downloads"
WORK="$SRCROOT/work"
SOURCE="$WORK/libresprite"
SYS="$WORK/sysroot"
STAGE="$SRCROOT/pkg"
OUT="$OUT_DIR/libresprite-${VER}-${REV}-x86_64.hpkg"

# fetch <file> <sha256> <url>
fetch() {
	if ! echo "$2  $DOWNLOADS/$1" | sha256sum -c >/dev/null 2>&1; then
		curl -fsSL --retry 3 -o "$DOWNLOADS/$1" "$3"
	fi
	echo "$2  $DOWNLOADS/$1" | sha256sum -c -
}

rm -rf "$WORK" "$STAGE"
mkdir -p "$DOWNLOADS" "$OUT_DIR" "$WORK" "$SYS"

# --- the libraries ---
while read -r where name sum; do
	[[ -n "$name" ]] || continue
	folder=build-packages/packages
	[[ "$where" == image ]] || folder=x86_64/current/packages
	fetch "$name-x86_64.hpkg" "$sum" "$HAIKUPORTS_URL/$folder/$name-x86_64.hpkg"
	"$PKG" extract -C "$SYS" "$DOWNLOADS/$name-x86_64.hpkg"
done <<< "$LIBRESPRITE_LIBS"
for file in $LIBRESPRITE_R5_LIBS; do
	"$PKG" extract -C "$SYS" "$(r5_pkg_fetch "$file" "$(r5_pkg_sha "$file")" "$(r5_pkg_url "$file")")"
done

# --- the source ---
archives=()
while read -r place project commit sum; do
	[[ -n "$place" ]] || continue
	file="${project#*/}-$commit.zip"
	fetch "$file" "$sum" "https://github.com/$project/archive/$commit.zip"
	archives+=("$file")
	rm -rf "$WORK/unpacked"
	python3 -I -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])' \
		"$DOWNLOADS/$file" "$WORK/unpacked"
	target="$SOURCE"
	[[ "$place" == . ]] || target="$SOURCE/$place"
	rm -rf "$target"
	mv "$WORK/unpacked/${project#*/}-$commit" "$target"
done <<< "$LIBRESPRITE_SOURCES"
tr -d '\r' < "$HERE/patches/r5.patch" | patch -p1 --forward --batch --fuzz=0 -d "$SOURCE"
# "Neutral Dark" is GPL version 3 and LibreSprite is GPL version 2 only, so
# it stays out. The program and its
# build look for "default", so that is LibreSprite's
# own classic skin here.
rm -rf "$SOURCE/data/skins/default"
mv "$SOURCE/data/skins/classic" "$SOURCE/data/skins/default"
for f in haiku_support.cpp haiku_support.h; do
	tr -d '\r' < "$HERE/src/$f" > "$SOURCE/src/base/$f"
done
tr -d '\r' < "$HERE/src/clip_haiku.cpp" > "$SOURCE/src/clip/clip_haiku.cpp"

# --- build ---
cat > "$WORK/haiku.cmake" <<CMAKEFILE
set(CMAKE_SYSTEM_NAME Haiku)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER $CC)
set(CMAKE_CXX_COMPILER $CXX)
set(CMAKE_SYSROOT $CROSS/sysroot)
set(CMAKE_FIND_ROOT_PATH $SYS $CROSS/sysroot)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(CMAKE_INCLUDE_PATH /develop/headers /develop/headers/SDL2)
set(CMAKE_LIBRARY_PATH /develop/lib /lib)
set(CMAKE_C_FLAGS_INIT "-I$SYS/develop/headers -ffile-prefix-map=$WORK/=")
set(CMAKE_CXX_FLAGS_INIT "-I$SYS/develop/headers -ffile-prefix-map=$WORK/=")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-L$REL/system/libroot -L$REL/kits -Wl,-rpath-link,$SYS/lib -Wl,--allow-shlib-undefined")
CMAKEFILE
# LibreSprite makes some of its source with a program of its own, which has to
# run on this computer.
fetch "tinyxml2-$TINYXML2_VERSION.zip" "$TINYXML2_SHA256" "$TINYXML2_URL"
python3 -I -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])' \
	"$DOWNLOADS/tinyxml2-$TINYXML2_VERSION.zip" "$WORK"
mkdir -p "$WORK/gen/base"
printf '#define HAVE_STDINT_H\n#define ASEPRITE_LITTLE_ENDIAN\n' > "$WORK/gen/base/config.h"
g++ -std=c++17 -O1 -w -I"$WORK/gen" -I"$SOURCE/src" -I"$WORK/tinyxml2-$TINYXML2_VERSION" \
	-o "$WORK/gen/gen" "$SOURCE"/src/gen/*.cpp \
	"$SOURCE"/src/base/{string,path,exception,file_handle,program_options,split_string,fs,time}.cpp \
	"$WORK/tinyxml2-$TINYXML2_VERSION/tinyxml2.cpp"
"$CMAKE" -S "$SOURCE" -B "$WORK/build" -G Ninja -DCMAKE_MAKE_PROGRAM="$NINJA" \
	-DCMAKE_TOOLCHAIN_FILE="$WORK/haiku.cmake" -DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_SKIP_RPATH=ON -DCMAKE_DISABLE_FIND_PACKAGE_PkgConfig=ON \
	-DHOST_GEN="$WORK/gen/gen" \
	-DCMAKE_EXE_LINKER_FLAGS="-lgcc_s -lnetwork"
	# -lgcc_s: with a static libgcc the libgcc_s.so.1 of libstdc++ does not
	# know this program's frames, and every exception ends it.
"$NINJA" -C "$WORK/build" libresprite

APPDIR="$STAGE/apps/LibreSprite"
APP="$APPDIR/LibreSprite"
mkdir -p "$APPDIR" "$STAGE/bin" "$STAGE/data/deskbar/menu/Applications" \
	"$STAGE/data/licenses" "$STAGE/documentation/packages/libresprite"
cp "$WORK/build/bin/libresprite" "$APP"
"$STRIP" "$APP"
cp -R "$SOURCE/data" "$APPDIR/data"
grep -q 'GNU GENERAL PUBLIC LICENSE' -r "$APPDIR/data" \
	&& { echo "ERROR: something in data/ has a licence of its own" >&2; exit 1; }

python3 -I "$HERE/make-icon.py" "$SOURCE/data/icons/ase16.png" "$WORK/icon.rdef"
tr -d '\r' < "$HERE/src/LibreSprite.rdef" > "$WORK/LibreSprite.rdef"
"$RC" -o "$WORK/LibreSprite.rsrc" "$WORK/LibreSprite.rdef" "$WORK/icon.rdef"
"$XRES" -o "$APP" "$WORK/LibreSprite.rsrc"
"$MIMESET" --mimedb "$MIMEDB" -f "$APP"
ln -s ../apps/LibreSprite/LibreSprite "$STAGE/bin/libresprite"
ln -s ../../../../apps/LibreSprite/LibreSprite \
	"$STAGE/data/deskbar/menu/Applications/LibreSprite"

# --- checks on what was built ---
if grep -qa "/boot/home" "$APP"; then
	echo "ERROR: a fixed home folder is in the program; every person has their own" >&2
	exit 1
fi
if grep -qaF -e "$HOME/" -e "$WORK" "$APP"; then
	echo "ERROR: a path of the build computer is in the program" >&2
	exit 1
fi
needed="$("$READELF" -d "$APP" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')"
[[ $'\n'"$needed"$'\n' == *$'\n'libgcc_s.so.1$'\n'* ]] \
	|| { echo "ERROR: the program does not link libgcc_s.so.1" >&2; exit 1; }
for lib in $needed; do
	case "$lib" in
		libbe.so|libroot.so|libnetwork.so|libstdc++.so.*|libgcc_s.so.*) ;;
		libarchive.so.*|libcurl.so.*|libfreetype.so.*|libgif.so.*|libjpeg.so.*|libpixman-1.so.*|libpng16.so.*|libSDL2-2.0.so.*|libSDL2_image-2.0.so.*|libtinyxml2.so.*|libz.so.*) ;;
		*) echo "ERROR: unexpected library $lib" >&2; exit 1 ;;
	esac
done

# --- package ---
# The licences of the libraries that are part of the program.
for text in src/{clip,flic,observable,undo}/LICENSE.txt third_party/duktape/LICENSE.txt \
		third_party/simpleini/LICENCE.txt third_party/modp_b64/LICENSE; do
	printf '%s\n\n' "== $(basename "$(dirname "$text")")"
	cat "$SOURCE/$text"
	echo
done > "$STAGE/data/licenses/LibreSprite libraries"
{
	printf '== qoi\n\n'
	sed -n '1,/^SOFTWARE\./p' "$SOURCE/third_party/qoi/qoi.h"
} >> "$STAGE/data/licenses/LibreSprite libraries"
grep -q 'Permission is hereby granted' <(sed -n '/^== qoi/,$p' "$STAGE/data/licenses/LibreSprite libraries") \
	|| { echo "ERROR: the licence of qoi was not found" >&2; exit 1; }
cp "$SOURCE/CONTRIBUTORS.md" "$STAGE/documentation/packages/libresprite/"
{
	cat <<TEXT
LibreSprite by David Capello and the contributors of Aseprite and
LibreSprite, enhanced for R5 Operating System. GNU General Public License,
version 2.
Archives:
TEXT
	while read -r place project commit sum; do
		[[ -n "$place" ]] || continue
		echo "https://github.com/$project/archive/$commit.zip"
		echo "  sha256 $sum"
	done <<< "$LIBRESPRITE_SOURCES"
	cat <<TEXT
R5's changes and the build script: distro/ports/libresprite in
https://github.com/r5-operating-system/r5os
TEXT
} > "$STAGE/documentation/packages/libresprite/SOURCE.txt"

cat > "$STAGE/.PackageInfo" <<TEXT
name			libresprite
version			${VER}-${REV}
architecture		x86_64
summary			"Animated sprite editor and pixel art tool, enhanced for R5"
description		"With LibreSprite you draw pixel art and make small animations. It works with layers and frames, and opens and saves PNG, GIF and Aseprite files.

This version is enhanced for R5 Operating System."
packager		"R5 Operating System Contributors"
vendor			"R5 Operating System"
copyrights {
	"2001-2016 David Capello and Aseprite contributors"
	"2016-2024 LibreSprite contributors"
	"2026 R5 Operating System Contributors"
}
licenses {
	"GNU GPL v2"
	"MIT"
	"LibreSprite libraries"
}
urls {
	"https://libresprite.github.io"
}
provides {
	libresprite = ${VER}
	app:LibreSprite = ${VER}
	cmd:libresprite = ${VER}
}
requires {
	${HAIKU_REQUIRES}
	lib:libarchive
	lib:libcurl
	lib:libfreetype
	lib:libgif
	lib:libjpeg
	lib:libpixman_1
	lib:libpng16
	lib:libSDL2_2.0
	lib:libSDL2_image_2.0
	lib:libtinyxml2
	lib:libz
}
TEXT
rm -f "$OUT"
"$PKG" create -C "$STAGE" "$OUT"
for file in "${archives[@]}"; do
	cp -f "$DOWNLOADS/$file" "$OUT_DIR/"
done
"$PKG" list "$OUT"
echo "created $OUT"
sha256sum "$OUT"
