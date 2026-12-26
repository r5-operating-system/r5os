#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Build PhotoGrabber for R5: the program in src/, with Haiku's own icon for it.
# What is different and why: README.md beside this script. Licences:
# docs/LICENSING.md, "PhotoGrabber".
#
# Run in WSL after a Haiku build that has this repository's libr5ui (it links
# the built libraries). Output: distro/packages/x86_64/photograbber-<ver>-<rev>
# -x86_64.hpkg. Publishing follows distro/packages/README.md and needs the
# owner's OK.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
HAIKU=${HAIKU:-$HOME/r5os/haiku}
SRCROOT=${SRCROOT:-$HOME/r5os/photograbber-build}
OUT_DIR=${OUT_DIR:-$ROOT/distro/packages/x86_64}

# shellcheck source=distro/ports/photograbber/photograbber.ref
. <(tr -d '\r' < "$HERE/photograbber.ref")

# Above HaikuPorts' 2.3.4-2.
VER=${PHOTOGRABBER_VERSION}.r5.1
REV=1
# The first R5 build whose libr5ui has BAboutPanel::SetVersionNote().
HAIKU_REQUIRES='haiku >= r1~beta6_r5_10121'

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
		"$REL/libs/r5storage/libr5storage.so" "$REL/kits/device/libdevice.so" \
		"$REL/kits/locale/liblocalestub.a" "$REL/kits/shared/libshared.a"; do
	[[ -e "$lib" ]] || { echo "ERROR: missing $lib (build the Haiku tree first)" >&2; exit 1; }
done

WORK="$SRCROOT/work"
STAGE="$SRCROOT/pkg"
APP="$STAGE/apps/PhotoGrabber"
OUT="$OUT_DIR/photograbber-${VER}-${REV}-x86_64.hpkg"

# --- source ---
mkdir -p "$SRCROOT" "$OUT_DIR"
rm -rf "$WORK" "$STAGE"
mkdir -p "$WORK/src" "$WORK/r5" "$WORK/obj"

copy() {
	local target="$1" file
	shift
	for file in "$@"; do
		tr -d '\r' < "$file" > "$target/$(basename "$file")"
	done
}
copy "$WORK/src" "$HERE"/src/*
# Copies of the public headers, so that no path of this computer is in the
# program.
copy "$WORK/r5" "$ROOT"/distro/ui/*.h "$ROOT"/distro/icons/*.h "$ROOT"/distro/storage/*.h

# --- build ---
CXXFLAGS=(--sysroot="$CROSS/sysroot" -std=c++17 -O2 -Wall -Wextra -Werror
	-Wno-multichar -Wno-unused-parameter
	-DPHOTOGRABBER_VERSION="\"$VER\"" -I"$WORK/src" -I"$WORK/r5"
	-I"$HAIKU/headers/private/interface" -I"$HAIKU/headers/private/shared"
	-ffile-prefix-map="$WORK/=" -ffile-prefix-map="$HAIKU/=")
export CXX WORK
printf '%s\n' "$WORK"/src/*.cpp \
	| xargs -P "$(nproc)" -I{} bash -c \
		'"$CXX" "${@:2}" -c -o "$WORK/obj/$(basename "$1" .cpp).o" "$1"' _ {} "${CXXFLAGS[@]}"

LIBDIRS=()
for dir in preferences/r5ui preferences/r5icons kits/tracker kits/interface \
		kits/locale kits/shared kits kits/translation kits/device libs/r5storage system/libroot; do
	LIBDIRS+=(-L"$REL/$dir" -Wl,-rpath-link,"$REL/$dir")
done
mkdir -p "$STAGE/apps" "$STAGE/data/deskbar/menu/Applications" \
	"$STAGE/documentation/packages/photograbber"
# _APP_: Tracker can load a program as an add-on, as with every program that
# Haiku builds.
"$CXX" --sysroot="$CROSS/sysroot" -Wl,--no-undefined -Wl,-soname=_APP_ \
	-Wl,--as-needed "${LIBDIRS[@]}" -o "$APP" "$WORK"/obj/*.o \
	-lr5ui -lr5icons -lr5storage -ldevice -ltranslation -llocalestub -lshared -lbe
"$STRIP" "$APP"
# The icon of Haiku's CodyCam, a camera.
tr -d '\r' < "$HAIKU/src/apps/codycam/CodyCam.rdef" \
	| sed -n '/^resource vector_icon/,/^};/p' > "$WORK/icon.rdef"
(( $(grep -c '\$"' "$WORK/icon.rdef") > 5 )) \
	|| { echo "ERROR: the icon was not found" >&2; exit 1; }
"$RC" -o "$WORK/app.rsrc" "$WORK/src/PhotoGrabber.rdef" "$WORK/icon.rdef"
"$XRES" -o "$APP" "$WORK/app.rsrc"
"$MIMESET" --mimedb "$MIMEDB" -f "$APP"
ln -s ../../../../apps/PhotoGrabber "$STAGE/data/deskbar/menu/Applications/PhotoGrabber"

# --- translations ---
SIGNATURE=x-vnd-Fishpond.PhotoGrabber
# -P: collectcatkeys does not read past the line marks of a preprocessor
"$CXX" "${CXXFLAGS[@]}" -DB_COLLECTING_CATKEYS -E -P "$WORK"/src/*.cpp > "$WORK/texts.pre"
"$COLLECT" -s "$SIGNATURE" -w -o "$WORK/en.catkeys" "$WORK/texts.pre"
(( $(wc -l < "$WORK/en.catkeys") > 20 )) \
	|| { echo "ERROR: the texts were not found" >&2; exit 1; }
mkdir -p "$WORK/no-locales" "$STAGE/data/locale/catalogs/$SIGNATURE"
python3 -I "$HERE/../bemines/make-catalogs.py" "$WORK/en.catkeys" \
	"$WORK/no-locales" "$HERE/locales" "$WORK/catkeys"
for keys in "$WORK"/catkeys/*.catkeys; do
	language="$(basename "$keys" .catkeys)"
	"$LINK" "$keys" -l "$language" -s "$SIGNATURE" \
		-o "$STAGE/data/locale/catalogs/$SIGNATURE/$language.catalog"
done

# --- checks on what was built ---
if grep -qaF -e /boot/home -e "$HOME/" -e "$WORK" "$APP"; then
	echo "ERROR: a fixed home folder or a path of the build computer is in $APP" >&2
	exit 1
fi
for lib in $("$READELF" -d "$APP" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'); do
	case "$lib" in
		libdevice.so|libr5storage.so|libtranslation.so|libr5ui.so|libr5icons.so|libbe.so|libroot.so|libstdc++.so.*|libgcc_s.so.*) ;;
		*) echo "ERROR: unexpected library $lib" >&2; exit 1 ;;
	esac
done

# --- package ---
cat > "$STAGE/documentation/packages/photograbber/SOURCE.txt" <<TEXT
PhotoGrabber by Jan-Rixt Van Hoye, enhanced for R5 Operating System. The
program is written again for R5 (MIT), the part that talks to the camera too;
the name and the idea are from PhotoGrabber. The icon is the one of Haiku's
CodyCam (MIT).
PhotoGrabber: ${PHOTOGRABBER_URL}
R5's program and the build script: distro/ports/photograbber in
https://github.com/r5-operating-system/r5os
TEXT

cat > "$STAGE/.PackageInfo" <<TEXT
name			photograbber
version			${VER}-${REV}
architecture		x86_64
summary			"Copies the photos of a memory card, enhanced for R5"
description		"PhotoGrabber copies photos and films to your Pictures, from a memory card
or another disk with photos. You can:
- See the photos of each day, with the new ones selected
- See which ones you have copied before
- Delete photos from the card

This version is enhanced for R5 Operating System."
packager		"R5 Operating System Contributors"
vendor			"R5 Operating System"
copyrights {
	"2010 Jan-Rixt Van Hoye"
	"Haiku, Inc."
	"2026 R5 Operating System Contributors"
}
licenses {
	"MIT"
}
urls {
	"https://github.com/HaikuArchives/PhotoGrabber"
}
provides {
	photograbber = ${VER}
	app:PhotoGrabber = ${VER}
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
