#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Build Lights Off for R5: the program in src/, with the sounds of Lights Off
# 1.1 from its source archive. What is different and why: README.md beside
# this script. Licences: docs/LICENSING.md, "Lights Off".
#
# The package text and what is provided come from HaikuPorts'
# lightsoff-1.1 recipe (MIT, see lightsoff.ref).
#
# Run in WSL after a Haiku build that has this repository's libr5ui (it links
# the built libraries). Output: distro/packages/x86_64/lightsoff-<ver>-<rev>
# -x86_64.hpkg and, beside it, the source archive. Publishing follows
# distro/packages/README.md and needs the owner's OK.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
HAIKU=${HAIKU:-$HOME/r5os/haiku}
SRCROOT=${SRCROOT:-$HOME/r5os/lightsoff-build}
OUT_DIR=${OUT_DIR:-$ROOT/distro/packages/x86_64}

# shellcheck source=distro/ports/lightsoff/lightsoff.ref
. <(tr -d '\r' < "$HERE/lightsoff.ref")

# Above HaikuPorts' 1.1-1 (a longer version with the same start is newer).
VER=${LIGHTSOFF_VERSION}.r5.1
REV=1
# The first R5 build whose libr5ui has BAboutPanel::SetVersionNote().
HAIKU_REQUIRES='haiku >= r1~beta6_r5_10121'

SIGNATURE=x-vnd.wgp-LightsOff
# LightsOffWindow.cpp's kSoundFiles
SOUNDS="click fanfare altwin"
# Shared by R5's games, compiled in (distro/apps/patience/Jamfile)
SHARED="Atlas ControllerInput GameSettings GameSounds GlassBoardView GlassQuad
	GlassTiles VulkanRenderer"
# Shared by the games in distro/ports, compiled in
COMMON="GameCard HelpWindow TopView"
# libvulkan itself is opened at run time (distro/apps/doubles/Jamfile)
VULKAN=${VULKAN:-$HOME/r5os/mesa-build/vulkan-headers-r5/install/include}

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

[[ -f "$VULKAN/vulkan/vulkan_r5.h" ]] || {
	echo "ERROR: missing $VULKAN/vulkan/vulkan_r5.h (build Mesa first)" >&2; exit 1; }

ARCHIVE="$SRCROOT/LightsOff-${LIGHTSOFF_VERSION}.tar.gz"
WORK="$SRCROOT/work"
STAGE="$SRCROOT/pkg"
OUT="$OUT_DIR/lightsoff-${VER}-${REV}-x86_64.hpkg"

# --- source: the archive by sha256, R5's own files ---
mkdir -p "$SRCROOT" "$OUT_DIR"
if ! echo "$LIGHTSOFF_SHA256  $ARCHIVE" | sha256sum -c --status 2>/dev/null; then
	curl -fL --retry 3 -o "$ARCHIVE" "$LIGHTSOFF_URL"
fi
echo "$LIGHTSOFF_SHA256  $ARCHIVE" | sha256sum -c -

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
for name in $COMMON; do
	for f in "$ROOT/distro/ports/games/common/$name".{cpp,h}; do
		tr -d '\r' < "$f" > "$WORK/shared/$(basename "$f")"
	done
done
tr -d '\r' < "$ROOT/distro/apps/doubles/doubles_spv.h" > "$WORK/shared/doubles_spv.h"
# Copies of the public headers, so that no path of this computer is in the
# program.
cp "$ROOT"/distro/ui/*.h "$ROOT"/distro/icons/*.h "$ROOT"/distro/game/lib/*.h "$WORK/r5/"

# --- build ---
CXXFLAGS=(--sysroot="$CROSS/sysroot" -std=c++17 -O2 -Wall -Wextra -Werror
	-Wno-multichar -Wno-unused-parameter
	-DLIGHTSOFF_VERSION="\"$VER\"" -I"$WORK/src" -I"$WORK/shared" -I"$WORK/r5"
	-I"$HAIKU/headers/private/interface" -I"$HAIKU/headers/private/shared"
	-isystem "$VULKAN" -DVK_USE_PLATFORM_VIEW_RFIVE
	-ffile-prefix-map="$WORK/=" -ffile-prefix-map="$HAIKU/="
	-ffile-prefix-map="$VULKAN/=")
export CXX WORK
printf '%s\n' "$WORK"/src/*.cpp "$WORK"/shared/*.cpp \
	| xargs -P "$(nproc)" -I{} bash -c \
		'"$CXX" "${@:2}" -c -o "$WORK/obj/$(basename "$1" .cpp).o" "$1"' _ {} "${CXXFLAGS[@]}"

LIBDIRS=()
for dir in preferences/r5ui preferences/r5icons preferences/r5game kits/tracker \
		kits/interface kits/game kits/locale kits system/libroot; do
	LIBDIRS+=(-L"$REL/$dir" -Wl,-rpath-link,"$REL/$dir")
done
mkdir -p "$STAGE/apps/LightsOff/media" "$STAGE/data/deskbar/menu/Applications" \
	"$STAGE/data/licenses" "$STAGE/data/locale/catalogs/$SIGNATURE" \
	"$STAGE/documentation/packages/lightsoff"
"$CXX" --sysroot="$CROSS/sysroot" -Wl,--no-undefined "${LIBDIRS[@]}" \
	-o "$STAGE/apps/LightsOff/LightsOff" "$WORK"/obj/*.o \
	-lr5ui -lr5icons -lr5game -lgame -llocalestub -lbe
"$STRIP" "$STAGE/apps/LightsOff/LightsOff"

# --- the sounds ---
for sound in $SOUNDS; do
	cp "$UPSTREAM/media/$sound.wav" "$STAGE/apps/LightsOff/media/"
done

# --- the resources ---
"$RC" -o "$WORK/LightsOff.rsrc" "$WORK/src/LightsOff.rdef" "$WORK/src/LightsOffIcon.rdef"
"$XRES" -o "$STAGE/apps/LightsOff/LightsOff" "$WORK/LightsOff.rsrc"
"$MIMESET" --mimedb "$MIMEDB" -f "$STAGE/apps/LightsOff/LightsOff"
ln -s ../../../../apps/LightsOff/LightsOff "$STAGE/data/deskbar/menu/Applications/Lights Off"

# --- the translations ---
# -P: collectcatkeys does not read past the line marks of a preprocessor
"$CXX" "${CXXFLAGS[@]}" -DB_COLLECTING_CATKEYS -E -P "$WORK"/src/*.cpp "$WORK/shared/HelpWindow.cpp" > "$WORK/texts.pre"
"$COLLECT" -s "$SIGNATURE" -w -o "$WORK/en.catkeys" "$WORK/texts.pre"
(( $(wc -l < "$WORK/en.catkeys") > 35 )) || { echo "ERROR: the texts were not found" >&2; exit 1; }
mkdir "$WORK/none"
	# 1.1 has no translations
python3 -I "$ROOT/distro/ports/bemines/make-catalogs.py" "$WORK/en.catkeys" \
	"$WORK/none" "$HERE/locales" "$WORK/catkeys"
for keys in "$WORK"/catkeys/*.catkeys; do
	language="$(basename "$keys" .catkeys)"
	"$LINK" "$keys" -l "$language" -s "$SIGNATURE" \
		-o "$STAGE/data/locale/catalogs/$SIGNATURE/$language.catalog"
done

# --- checks on what was built ---
APP="$STAGE/apps/LightsOff/LightsOff"
if grep -qa "/boot/home" "$APP"; then
	echo "ERROR: a fixed home folder is in the program; every person has their own" >&2
	exit 1
fi
if grep -qaF -e "$HOME/" -e "$WORK" "$APP"; then
	echo "ERROR: a path of the build computer is in the program" >&2
	exit 1
fi
if [[ -n "$(find "$STAGE/apps" -type l)" ]]; then
	echo "ERROR: a link is in the program folder" >&2
	exit 1
fi
needed="$("$READELF" -d "$APP" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')"
for lib in $needed; do
	case "$lib" in
		libbe.so|libroot.so|libgame.so|libr5ui.so|libr5icons.so|libr5game.so|libstdc++.so.*|libgcc_s.so.*) ;;
		*) echo "ERROR: unexpected library $lib" >&2; exit 1 ;;
	esac
done

# --- package ---
tr -d '\r' < "$UPSTREAM/LICENSE" > "$STAGE/data/licenses/Lights Off"
cat > "$STAGE/documentation/packages/lightsoff/SOURCE.txt" <<TEXT
Lights Off ${LIGHTSOFF_VERSION} by DarkWyrm and Owen Pan, enhanced for R5
Operating System.
Archive: ${LIGHTSOFF_URL}
  sha256 ${LIGHTSOFF_SHA256}
R5's program and the build script: distro/ports/lightsoff in
https://github.com/r5-operating-system/r5os
TEXT

cat > "$STAGE/.PackageInfo" <<TEXT
name			lightsoff
version			${VER}-${REV}
architecture		x86_64
summary			"Turn all the lights off, enhanced for R5"
description		"Lights Off is a puzzle with a field of lights. Press a light and it goes on or off, and so do the lights beside it. Turn them all off in as few moves as you can. There are 1050 puzzles in eleven packs, and random puzzles on fields from 3 by 3 to 8 by 8.

This version is enhanced for R5 Operating System. It has the look of R5's own games."
packager		"R5 Operating System Contributors"
vendor			"R5 Operating System"
copyrights {
	"2005 DarkWyrm"
	"2018 Owen Pan"
	"2018 Humdinger (icon)"
	"2026 R5 Operating System Contributors"
}
licenses {
	"Lights Off"
	"MIT"
}
urls {
	"https://github.com/HaikuArchives/LightsOff"
}
provides {
	lightsoff = ${VER}
	app:LightsOff = ${VER}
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
