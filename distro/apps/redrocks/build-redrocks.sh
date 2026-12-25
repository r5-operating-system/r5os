#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Build the package of Red Rocks (docs/design/RED-ROCKS.md). It is a package
# the person installs from Appsolutely and not on the image (owner, 25 Dec
# 2026). It has no file of the game.
#
# Run in WSL after a Haiku build that has this repository's libr5ui (it links
# the built libraries). Output: distro/packages/x86_64/redrocks-<ver>-<rev>
# -x86_64.hpkg. Publishing follows distro/packages/README.md, with the role
# "app", and needs the owner's OK.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
HAIKU=${HAIKU:-$HOME/r5os/haiku}
SRCROOT=${SRCROOT:-$HOME/r5os/redrocks-build}
OUT_DIR=${OUT_DIR:-$ROOT/distro/packages/x86_64}

# The version in RedRocks.rdef, which About shows.
VER=1.0.0
REV=2
# The first R5 build whose libr5ui has BFirstStartWindow.
HAIKU_REQUIRES='haiku >= r1~beta6_r5_10123'

SIGNATURE=x-vnd.R5-RedRocks
# Shared by R5's games, compiled in
SHARED="BestTimesCard ControllerInput GameSettings"

GEN="$HAIKU/generated.x86_64"
CROSS="$GEN/cross-tools-x86_64"
CXX="$CROSS/bin/x86_64-unknown-haiku-g++"
STRIP="$CROSS/bin/x86_64-unknown-haiku-strip"
READELF="$CROSS/bin/x86_64-unknown-haiku-readelf"
TOOLS="$GEN/objects/linux/x86_64/release/tools"
PKG="$TOOLS/package/package"
RC="$TOOLS/rc/rc"
XRES="$TOOLS/xres"
MIMESET="$TOOLS/mimeset"
COLLECT="$TOOLS/locale/collectcatkeys"
LINK="$TOOLS/locale/linkcatkeys"
MIMEDB="$GEN/objects/common/data/mime_db/mime_db"
REL="$GEN/objects/haiku/x86_64/release"
export LD_LIBRARY_PATH="$GEN/objects/linux/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in "$CXX" "$STRIP" "$READELF" "$PKG" "$RC" "$XRES" "$MIMESET" "$COLLECT" "$LINK"; do
	[[ -x "$tool" ]] || { echo "ERROR: missing $tool (build the Haiku tree first)" >&2; exit 1; }
done
for lib in "$REL/preferences/r5ui/libr5ui.so" "$REL/preferences/r5icons/libr5icons.so" \
		"$REL/preferences/r5game/libr5game.so" "$REL/kits/media/libmedia.so" \
		"$REL/kits/locale/liblocalestub.a"; do
	[[ -e "$lib" ]] || { echo "ERROR: missing $lib (build the Haiku tree first)" >&2; exit 1; }
done

grep -q "major  = 1," "$HERE/RedRocks.rdef" && [[ $VER == 1.* ]] || {
	echo "ERROR: VER is not the version in RedRocks.rdef" >&2; exit 1; }

WORK="$SRCROOT/work"
STAGE="$SRCROOT/pkg"
OUT="$OUT_DIR/redrocks-${VER}-${REV}-x86_64.hpkg"

mkdir -p "$SRCROOT" "$OUT_DIR"
rm -rf "$WORK" "$STAGE"
mkdir -p "$WORK/src" "$WORK/r5" "$WORK/shared" "$WORK/obj"

for f in "$HERE"/*.cpp "$HERE"/*.h "$HERE"/*.rdef; do
	tr -d '\r' < "$f" > "$WORK/src/$(basename "$f")"
done
for name in $SHARED; do
	for f in "$ROOT/distro/apps/doubles/$name".{cpp,h}; do
		tr -d '\r' < "$f" > "$WORK/shared/$(basename "$f")"
	done
done
# Copies of the public headers, so that no path of this computer is in the
# program.
cp "$ROOT"/distro/ui/*.h "$ROOT"/distro/icons/*.h "$ROOT"/distro/game/lib/*.h "$WORK/r5/"

# --- build ---
CXXFLAGS=(--sysroot="$CROSS/sysroot" -std=c++17 -O2 -Wall -Wextra -Werror
	-Wno-multichar -Wno-unused-parameter
	-I"$WORK/src" -I"$WORK/shared" -I"$WORK/r5"
	-I"$HAIKU/headers/private/interface" -I"$HAIKU/headers/private/shared"
	-ffile-prefix-map="$WORK/=" -ffile-prefix-map="$HAIKU/=")
export CXX WORK
printf '%s\n' "$WORK"/src/*.cpp "$WORK"/shared/*.cpp \
	| xargs -P "$(nproc)" -I{} bash -c \
		'"$CXX" "${@:2}" -c -o "$WORK/obj/$(basename "$1" .cpp).o" "$1"' _ {} "${CXXFLAGS[@]}"

LIBDIRS=()
for dir in preferences/r5ui preferences/r5icons preferences/r5game kits/tracker \
		kits/interface kits/media kits/locale kits system/libroot; do
	LIBDIRS+=(-L"$REL/$dir" -Wl,-rpath-link,"$REL/$dir")
done
APP="$STAGE/apps/RedRocks"
mkdir -p "$STAGE/apps" "$STAGE/data/deskbar/menu/Games" \
	"$STAGE/data/locale/catalogs/$SIGNATURE"
"$CXX" --sysroot="$CROSS/sysroot" -Wl,--no-undefined "${LIBDIRS[@]}" \
	-o "$APP" "$WORK"/obj/*.o \
	-lr5ui -lr5icons -lr5game -ltracker -lmedia -llocalestub -lbe
"$STRIP" "$APP"

# --- the resources ---
"$RC" -o "$WORK/RedRocks.rsrc" "$WORK/src/RedRocks.rdef"
"$XRES" -o "$APP" "$WORK/RedRocks.rsrc"
"$MIMESET" --mimedb "$MIMEDB" -f "$APP"
ln -s ../../../../apps/RedRocks "$STAGE/data/deskbar/menu/Games/Red Rocks"

# --- the translations ---
# -P: collectcatkeys does not read past the line marks of a preprocessor
"$CXX" "${CXXFLAGS[@]}" -DB_COLLECTING_CATKEYS -E -P "$WORK"/src/*.cpp > "$WORK/texts.pre"
"$COLLECT" -s "$SIGNATURE" -w -o "$WORK/en.catkeys" "$WORK/texts.pre"
(( $(wc -l < "$WORK/en.catkeys") > 30 )) || { echo "ERROR: the texts were not found" >&2; exit 1; }
python3 "$HERE/make-catalogs.py" "$ROOT" "$WORK/en.catkeys" "$WORK/catkeys"
for keys in "$WORK"/catkeys/*.catkeys; do
	language="$(basename "$keys" .catkeys)"
	"$LINK" "$keys" -l "$language" -s "$SIGNATURE" \
		-o "$STAGE/data/locale/catalogs/$SIGNATURE/$language.catalog"
done

# --- checks on what was built ---
if grep -qa "/boot/home" "$APP"; then
	echo "ERROR: a fixed home folder is in the program; every person has their own" >&2
	exit 1
fi
if grep -qaF -e "$HOME/" -e "$WORK" "$APP"; then
	echo "ERROR: a path of the build computer is in the program" >&2
	exit 1
fi
# Nothing of the game may be in the package.
if [[ "$(find "$STAGE/apps" -type f | wc -l)" != 1 || -n "$(find "$STAGE" -iname '*.ck1' -o -iname '*.exe')" ]]; then
	echo "ERROR: more than the program is in the package" >&2
	exit 1
fi
needed="$("$READELF" -d "$APP" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')"
for lib in $needed; do
	case "$lib" in
		libbe.so|libroot.so|libmedia.so|libtracker.so|libr5ui.so|libr5icons.so|libr5game.so|libstdc++.so.*|libgcc_s.so.*) ;;
		*) echo "ERROR: unexpected library $lib" >&2; exit 1 ;;
	esac
done

# --- package ---
cat > "$STAGE/.PackageInfo" <<TEXT
name			redrocks
version			${VER}-${REV}
architecture		x86_64
summary			"Plays the first Commander Keen episode with your own files"
description		"Red Rocks is a platform game for people who already have the first Commander Keen episode. On the first start you choose the folder with your game files. Red Rocks reads them where they are and changes nothing in them.

It has the map, all sixteen levels, sound, five saved games, high scores and full screen, and plays with the keyboard or a game controller.

The files of the game are not in this package: you need your own copy. The program is new and made for R5 Operating System. Some speeds are guessed, so it feels close to the original and not the same. Commander Keen belongs to its owners, who have nothing to do with Red Rocks."
packager		"R5 Operating System Contributors"
vendor			"R5 Operating System"
copyrights {
	"2026 R5 Operating System Contributors"
}
licenses {
	"MIT"
}
urls {
	"https://github.com/r5-operating-system/r5os"
}
provides {
	redrocks = ${VER}
	app:RedRocks = ${VER}
}
requires {
	${HAIKU_REQUIRES}
}
TEXT
rm -f "$OUT"
"$PKG" create -C "$STAGE" "$OUT"
"$PKG" list "$OUT"
echo "created $OUT"
sha256sum "$OUT"
