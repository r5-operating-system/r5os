#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Build BeMines for R5: the program in src/, with the pictures, the sounds,
# the icon and the translations of BeMines 1.2.1 from its source archive.
# What is different and why: README.md beside this script. Licences:
# docs/LICENSING.md, "BeMines".
#
# The package text and what is provided come from HaikuPorts'
# bemines-1.2.1 recipe (MIT, see bemines.ref).
#
# Run in WSL after a Haiku build that has this repository's libr5ui (it links
# the built libraries). Output: distro/packages/x86_64/bemines-<ver>-<rev>
# -x86_64.hpkg and, beside it, the source archive. Publishing follows
# distro/packages/README.md and needs the owner's OK.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
HAIKU=${HAIKU:-$HOME/r5os/haiku}
SRCROOT=${SRCROOT:-$HOME/r5os/bemines-build}
OUT_DIR=${OUT_DIR:-$ROOT/distro/packages/x86_64}

# shellcheck source=distro/ports/bemines/bemines.ref
. <(tr -d '\r' < "$HERE/bemines.ref")

# Above HaikuPorts' 1.2.1-1 (a longer version with the same start is newer).
VER=${BEMINES_VERSION}.r5.1
REV=2
# The first R5 build whose libr5ui has BAboutPanel::SetVersionNote().
HAIKU_REQUIRES='haiku >= r1~beta6_r5_10121'

SIGNATURE=x-vnd.dw-BeMines
# The picture sets. Gnome is left out: where its pictures come from is not
# known (docs/LICENSING.md).
SETS="Default Be Classic Gray"
# TileSet.cpp's kTileFiles and kFaceFiles
PICTURES="unmarked down tilebase mine1 mine2 mine3 mine4 mine5 mine6 mine7
	mine8 flag question mine hit notmine smileybase smiley-worry smiley-win
	smiley-lose"
SOUNDS="click win lose"
# Shared by R5's games, compiled in (distro/apps/patience/Jamfile)
SHARED="BestTimesCard ControllerInput GameClock GameSettings GameSounds
	GlassTiles ScoreView"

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
		"$REL/kits/locale/liblocalestub.a"; do
	[[ -e "$lib" ]] || { echo "ERROR: missing $lib (build the Haiku tree first)" >&2; exit 1; }
done

[[ -f "$ROOT/LICENSES/CC-BY-3.0.txt" ]] || {
	echo "ERROR: missing LICENSES/CC-BY-3.0.txt (a sparse checkout leaves it out)" >&2; exit 1; }

ARCHIVE="$SRCROOT/BeMines-${BEMINES_VERSION}.tar.gz"
WORK="$SRCROOT/work"
STAGE="$SRCROOT/pkg"
OUT="$OUT_DIR/bemines-${VER}-${REV}-x86_64.hpkg"

# --- source: the archive by sha256, R5's own files ---
mkdir -p "$SRCROOT" "$OUT_DIR"
if ! echo "$BEMINES_SHA256  $ARCHIVE" | sha256sum -c --status 2>/dev/null; then
	curl -fL --retry 3 -o "$ARCHIVE" "$BEMINES_URL"
fi
echo "$BEMINES_SHA256  $ARCHIVE" | sha256sum -c -

rm -rf "$WORK" "$STAGE"
mkdir -p "$WORK/upstream" "$WORK/src" "$WORK/r5" "$WORK/shared" "$WORK/obj"
tar -xzf "$ARCHIVE" -C "$WORK/upstream" --strip-components=1 --no-same-owner
UPSTREAM="$WORK/upstream"

for f in "$HERE"/src/*; do
	tr -d '\r' < "$f" > "$WORK/src/$(basename "$f")"
done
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
	-DBEMINES_VERSION="\"$VER\"" -I"$WORK/src" -I"$WORK/shared" -I"$WORK/r5"
	-I"$HAIKU/headers/private/interface" -I"$HAIKU/headers/private/shared"
	-ffile-prefix-map="$WORK/=" -ffile-prefix-map="$HAIKU/=")
export CXX WORK
printf '%s\n' "$WORK"/src/*.cpp "$WORK"/shared/*.cpp \
	| xargs -P "$(nproc)" -I{} bash -c \
		'"$CXX" "${@:2}" -c -o "$WORK/obj/$(basename "$1" .cpp).o" "$1"' _ {} "${CXXFLAGS[@]}"

LIBDIRS=()
for dir in preferences/r5ui preferences/r5icons preferences/r5game kits/tracker \
		kits/interface kits/game kits/locale kits kits/translation system/libroot; do
	LIBDIRS+=(-L"$REL/$dir" -Wl,-rpath-link,"$REL/$dir")
done
mkdir -p "$STAGE/apps/BeMines/themes" "$STAGE/data/deskbar/menu/Applications" \
	"$STAGE/data/licenses" "$STAGE/data/locale/catalogs/$SIGNATURE" \
	"$STAGE/documentation/packages/bemines"
"$CXX" --sysroot="$CROSS/sysroot" -Wl,--no-undefined "${LIBDIRS[@]}" \
	-o "$STAGE/apps/BeMines/BeMines" "$WORK"/obj/*.o \
	-lr5ui -lr5icons -lr5game -lgame -ltranslation -llocalestub -lbe
"$STRIP" "$STAGE/apps/BeMines/BeMines"

# --- the pictures and the sounds ---
for set in $SETS; do
	mkdir "$STAGE/apps/BeMines/themes/$set"
	for picture in $PICTURES; do
		cp -L "$UPSTREAM/themes/$set/$picture.png" "$STAGE/apps/BeMines/themes/$set/"
	done
done
for sound in $SOUNDS; do
	cp "$UPSTREAM/themes/Default/$sound.ogg" "$STAGE/apps/BeMines/themes/Default/"
done

# --- the resources: R5's, with BeMines' own icon ---
tr -d '\r' < "$UPSTREAM/src/BeMines.rdef" | sed -n '/^resource vector_icon/,/^};/p' > "$WORK/icon.rdef"
grep -q '^};' "$WORK/icon.rdef" || { echo "ERROR: the icon is not in BeMines.rdef" >&2; exit 1; }
"$RC" -o "$WORK/BeMines.rsrc" "$WORK/src/BeMines.rdef" "$WORK/icon.rdef"
"$XRES" -o "$STAGE/apps/BeMines/BeMines" "$WORK/BeMines.rsrc"
"$MIMESET" --mimedb "$MIMEDB" -f "$STAGE/apps/BeMines/BeMines"
ln -s ../../../../apps/BeMines/BeMines "$STAGE/data/deskbar/menu/Applications/BeMines"

# --- the translations ---
# -P: collectcatkeys does not read past the line marks of a preprocessor
"$CXX" "${CXXFLAGS[@]}" -DB_COLLECTING_CATKEYS -E -P "$WORK"/src/*.cpp > "$WORK/texts.pre"
"$COLLECT" -s "$SIGNATURE" -w -o "$WORK/en.catkeys" "$WORK/texts.pre"
(( $(wc -l < "$WORK/en.catkeys") > 50 )) || { echo "ERROR: the texts were not found" >&2; exit 1; }
python3 -I "$HERE/make-catalogs.py" "$WORK/en.catkeys" "$UPSTREAM/src/locales" \
	"$HERE/locales" "$WORK/catkeys"
for keys in "$WORK"/catkeys/*.catkeys; do
	language="$(basename "$keys" .catkeys)"
	"$LINK" "$keys" -l "$language" -s "$SIGNATURE" \
		-o "$STAGE/data/locale/catalogs/$SIGNATURE/$language.catalog"
done

# --- checks on what was built ---
APP="$STAGE/apps/BeMines/BeMines"
if grep -qa "/boot/home" "$APP"; then
	echo "ERROR: a fixed home folder is in the program; every person has their own" >&2
	exit 1
fi
if grep -qaF -e "$HOME/" -e "$WORK" "$APP"; then
	echo "ERROR: a path of the build computer is in the program" >&2
	exit 1
fi
if [[ -n "$(find "$STAGE/apps" -type l)" || -e "$STAGE/apps/BeMines/themes/Gnome" ]]; then
	echo "ERROR: a link or the Gnome pictures are in the program folder" >&2
	exit 1
fi
needed="$("$READELF" -d "$APP" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')"
for lib in $needed; do
	case "$lib" in
		libbe.so|libroot.so|libgame.so|libtranslation.so|libr5ui.so|libr5icons.so|libr5game.so|libstdc++.so.*|libgcc_s.so.*) ;;
		*) echo "ERROR: unexpected library $lib" >&2; exit 1 ;;
	esac
done

# --- package ---
tr -d '\r' < "$HERE/LICENSE.bemines" > "$STAGE/data/licenses/BeMines"
tr -d '\r' < "$ROOT/LICENSES/CC-BY-3.0.txt" > "$STAGE/data/licenses/CC-BY-3.0"
cat > "$STAGE/documentation/packages/bemines/SOURCE.txt" <<TEXT
BeMines ${BEMINES_VERSION} by DarkWyrm and HaikuArchives, enhanced for R5
Operating System.
Archive: ${BEMINES_URL}
  sha256 ${BEMINES_SHA256}
R5's program and the build script: distro/ports/bemines in
https://github.com/r5-operating-system/r5os
TEXT

cat > "$STAGE/.PackageInfo" <<TEXT
name			bemines
version			${VER}-${REV}
architecture		x86_64
summary			"Find the mines, enhanced for R5"
description		"BeMines is the game of finding the mines without stepping on one. The numbers tell how many mines are around a tile. There are three levels, a field of your own size, best times and achievements.

This version is enhanced for R5 Operating System. It has the look of R5's own games, and the field grows with the window."
packager		"R5 Operating System Contributors"
vendor			"R5 Operating System"
copyrights {
	"2007-2009 DarkWyrm"
	"2013-2025 The HaikuArchives Team"
	"Sebastian (click sound)"
	"Mike Koenig (win and lose sounds)"
	"2026 R5 Operating System Contributors"
}
licenses {
	"BeMines"
	"CC-BY-3.0"
	"MIT"
}
urls {
	"https://github.com/HaikuArchives/BeMines"
}
provides {
	bemines = ${VER}
	app:BeMines = ${VER}
}
requires {
	${HAIKU_REQUIRES}
}
TEXT
rm -f "$OUT"
"$PKG" create -C "$STAGE" "$OUT"
cp -f "$ARCHIVE" "$OUT_DIR/"
"$PKG" list "$OUT"
echo "created $OUT"
sha256sum "$OUT" "$OUT_DIR/$(basename "$ARCHIVE")"
