#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Build the package of Red Rocks. What it is and how it was written:
# docs/design/RED-ROCKS.md.
#
# Run in WSL after a Haiku build that has this repository's libr5ui (it links
# the built libraries). Output: distro/packages/x86_64/redrocks-<ver>-<rev>
# -x86_64.hpkg. Publishing follows distro/packages/README.md and needs the
# owner's OK.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
HAIKU=${HAIKU:-$HOME/r5os/haiku}
SRCROOT=${SRCROOT:-$HOME/r5os/redrocks-build}
OUT_DIR=${OUT_DIR:-$ROOT/distro/packages/x86_64}

VER=1.1.0
REV=1
# The first R5 build whose libr5ui has BFirstStartWindow.
HAIKU_REQUIRES='haiku >= r1~beta6_r5_10123'

SIGNATURE=x-vnd.R5-RedRocks
# Shared by R5's games, compiled in (distro/apps/patience/Jamfile)
SHARED="BestTimesCard ControllerInput GameSettings GlassTiles"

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
		"$REL/preferences/r5game/libr5game.so" "$REL/kits/game/libgame.so" \
		"$REL/kits/media/libmedia.so" "$REL/kits/tracker/libtracker.so" \
		"$REL/kits/locale/liblocalestub.a"; do
	[[ -e "$lib" ]] || { echo "ERROR: missing $lib (build the Haiku tree first)" >&2; exit 1; }
done

WORK="$SRCROOT/work"
STAGE="$SRCROOT/pkg"
OUT="$OUT_DIR/redrocks-${VER}-${REV}-x86_64.hpkg"

# --- source ---
rm -rf "$WORK" "$STAGE"
mkdir -p "$OUT_DIR" "$WORK/src" "$WORK/engine" "$WORK/r5" "$WORK/shared" "$WORK/obj"
for part in src engine; do
	for f in "$HERE/$part"/*; do
		tr -d '\r' < "$f" > "$WORK/$part/$(basename "$f")"
	done
done
tr -d '\r' < "$HERE/RedRocks.rdef" > "$WORK/RedRocks.rdef"
for name in $SHARED; do
	for f in "$ROOT/distro/apps/doubles/$name".{cpp,h}; do
		tr -d '\r' < "$f" > "$WORK/shared/$(basename "$f")"
	done
done
# GlassTiles reads these two.
for header in Atlas GlassQuad; do
	tr -d '\r' < "$ROOT/distro/apps/doubles/$header.h" > "$WORK/shared/$header.h"
done
# Copies of the public headers, so that no path of this computer is in the
# program.
cp "$ROOT"/distro/ui/*.h "$ROOT"/distro/icons/*.h "$ROOT"/distro/game/lib/*.h "$WORK/r5/"

# --- build ---
CXXFLAGS=(--sysroot="$CROSS/sysroot" -std=c++17 -O2 -Wall -Wextra -Werror
	-Wno-multichar -Wno-unused-parameter
	-I"$WORK/src" -I"$WORK/engine" -I"$WORK/shared" -I"$WORK/r5"
	-I"$HAIKU/headers/private/interface" -I"$HAIKU/headers/private/shared"
	-ffile-prefix-map="$WORK/=" -ffile-prefix-map="$HAIKU/=")
export CXX WORK
printf '%s\n' "$WORK"/src/*.cpp "$WORK"/engine/*.cpp "$WORK"/shared/*.cpp \
	| xargs -P "$(nproc)" -I{} bash -c \
		'"$CXX" "${@:2}" -c -o "$WORK/obj/$(basename "$1" .cpp).o" "$1"' _ {} "${CXXFLAGS[@]}"

LIBDIRS=()
for dir in preferences/r5ui preferences/r5icons preferences/r5game kits/tracker \
		kits/interface kits/game kits/media kits/locale kits kits/translation \
		system/libroot; do
	LIBDIRS+=(-L"$REL/$dir" -Wl,-rpath-link,"$REL/$dir")
done
APP="$STAGE/apps/RedRocks"
mkdir -p "$STAGE/apps" "$STAGE/data/deskbar/menu/Games" \
	"$STAGE/data/locale/catalogs/$SIGNATURE"
"$CXX" --sysroot="$CROSS/sysroot" -Wl,--no-undefined "${LIBDIRS[@]}" \
	-o "$APP" "$WORK"/obj/*.o \
	-lr5ui -lr5icons -lr5game -lgame -lmedia -ltracker -ltranslation \
	-llocalestub -lbe
"$STRIP" "$APP"
"$RC" -o "$WORK/RedRocks.rsrc" "$WORK/RedRocks.rdef"
"$XRES" -o "$APP" "$WORK/RedRocks.rsrc"
"$MIMESET" --mimedb "$MIMEDB" -f "$APP"
# The name of a link is what the menu shows.
ln -s ../../../../apps/RedRocks "$STAGE/data/deskbar/menu/Games/Red Rocks"

# --- the translations ---
# -P: collectcatkeys does not read past the line marks of a preprocessor
"$CXX" "${CXXFLAGS[@]}" -DB_COLLECTING_CATKEYS -E -P "$WORK"/src/*.cpp > "$WORK/texts.pre"
"$COLLECT" -s "$SIGNATURE" -w -o "$WORK/en.catkeys" "$WORK/texts.pre"
(( $(wc -l < "$WORK/en.catkeys") > 35 )) || { echo "ERROR: the texts were not found" >&2; exit 1; }
python3 -I "$ROOT/distro/ports/bemines/make-catalogs.py" "$WORK/en.catkeys" - \
	"$HERE/locales" "$WORK/catkeys" | tee "$WORK/catalogs.txt"
if grep -v ' 0 in English$' "$WORK/catalogs.txt"; then
	echo "ERROR: a text has no translation in locales" >&2
	exit 1
fi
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
# Nothing of the game may be in the package: only what is made above.
extra="$(cd "$STAGE" && find . -type f ! -path ./apps/RedRocks ! -name '*.catalog')"
if [[ -n "$extra" ]]; then
	echo "ERROR: unexpected files in the package: $extra" >&2
	exit 1
fi
needed="$("$READELF" -d "$APP" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')"
for lib in $needed; do
	case "$lib" in
		libbe.so|libroot.so|libgame.so|libmedia.so|libtracker.so|libtranslation.so|libr5ui.so|libr5icons.so|libr5game.so|libstdc++.so.*|libgcc_s.so.*) ;;
		*) echo "ERROR: unexpected library $lib" >&2; exit 1 ;;
	esac
done

# --- package ---
cat > "$STAGE/.PackageInfo" <<TEXT
name			redrocks
version			${VER}-${REV}
architecture		x86_64
summary			"Play the first Commander Keen episode with your own files"
description		"Red Rocks plays the first Commander Keen episode for people who have the game. Choose the folder with your own copy, version 1.34, and play it in a window or on the full screen, with the keyboard, a game controller or a touch screen.

The files stay where they are. Red Rocks itself has no pictures, levels, sounds or texts of the game.

Red Rocks is a new program by the makers of R5 Operating System. It is not made or approved by the makers or owners of Commander Keen."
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
