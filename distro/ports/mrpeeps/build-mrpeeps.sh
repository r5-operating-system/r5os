#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Build Mr. Peeps for R5: the program in src/, with Haiku's own icon for it.
# What is different and why: README.md beside this script. Licences:
# docs/LICENSING.md, "Mr. Peeps".
#
# Run in WSL after a Haiku build that has this repository's libr5ui (it links
# the built libraries). Output: distro/packages/x86_64/mrpeeps-<ver>-<rev>
# -x86_64.hpkg. Publishing follows distro/packages/README.md and needs the
# owner's OK.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
HAIKU=${HAIKU:-$HOME/r5os/haiku}
SRCROOT=${SRCROOT:-$HOME/r5os/mrpeeps-build}
OUT_DIR=${OUT_DIR:-$ROOT/distro/packages/x86_64}

# shellcheck source=distro/ports/mrpeeps/mrpeeps.ref
. <(tr -d '\r' < "$HERE/mrpeeps.ref")

# Above HaikuPorts' 1.2-4.
VER=${MRPEEPS_VERSION}.r5.1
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
		"$REL/kits/locale/liblocalestub.a" "$REL/kits/shared/libshared.a"; do
	[[ -e "$lib" ]] || { echo "ERROR: missing $lib (build the Haiku tree first)" >&2; exit 1; }
done

WORK="$SRCROOT/work"
STAGE="$SRCROOT/pkg"
APP="$STAGE/apps/MrPeeps"
OUT="$OUT_DIR/mrpeeps-${VER}-${REV}-x86_64.hpkg"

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
copy "$WORK/r5" "$ROOT"/distro/ui/*.h "$ROOT"/distro/icons/*.h

# --- build ---
CXXFLAGS=(--sysroot="$CROSS/sysroot" -std=c++17 -O2 -Wall -Wextra -Werror
	-Wno-multichar -Wno-unused-parameter
	-DMRPEEPS_VERSION="\"$VER\"" -I"$WORK/src" -I"$WORK/r5"
	-I"$HAIKU/headers/private/interface" -I"$HAIKU/headers/private/shared"
	-ffile-prefix-map="$WORK/=" -ffile-prefix-map="$HAIKU/=")
export CXX WORK
printf '%s\n' "$WORK"/src/*.cpp \
	| xargs -P "$(nproc)" -I{} bash -c \
		'"$CXX" "${@:2}" -c -o "$WORK/obj/$(basename "$1" .cpp).o" "$1"' _ {} "${CXXFLAGS[@]}"

LIBDIRS=()
for dir in preferences/r5ui preferences/r5icons kits/tracker kits/interface \
		kits/locale kits/shared kits kits/translation system/libroot; do
	LIBDIRS+=(-L"$REL/$dir" -Wl,-rpath-link,"$REL/$dir")
done
mkdir -p "$STAGE/apps" "$STAGE/data/deskbar/menu/Applications" \
	"$STAGE/documentation/packages/mrpeeps"
# _APP_: Tracker can load a program as an add-on, as with every program that
# Haiku builds.
"$CXX" --sysroot="$CROSS/sysroot" -Wl,--no-undefined -Wl,-soname=_APP_ \
	-Wl,--as-needed "${LIBDIRS[@]}" -o "$APP" "$WORK"/obj/*.o \
	-lr5ui -lr5icons -ltracker -ltranslation -llocalestub -lshared -lbe
"$STRIP" "$APP"
# The icon of Haiku's People, which keeps the same files.
tr -d '\r' < "$HAIKU/src/apps/people/People.rdef" \
	| sed -n '/^resource vector_icon/,/^};/p' > "$WORK/icon.rdef"
(( $(grep -c '\$"' "$WORK/icon.rdef") > 5 )) \
	|| { echo "ERROR: the icon was not found" >&2; exit 1; }
"$RC" -o "$WORK/app.rsrc" "$WORK/src/MrPeeps.rdef" "$WORK/icon.rdef"
"$XRES" -o "$APP" "$WORK/app.rsrc"
"$MIMESET" --mimedb "$MIMEDB" -f "$APP"
ln -s ../../../../apps/MrPeeps "$STAGE/data/deskbar/menu/Applications/Mr. Peeps"

# --- translations ---
SIGNATURE=x-vnd.wgp-MrPeeps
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
		libtracker.so|libtranslation.so|libr5ui.so|libr5icons.so|libbe.so|libroot.so|libstdc++.so.*|libgcc_s.so.*) ;;
		*) echo "ERROR: unexpected library $lib" >&2; exit 1 ;;
	esac
done

# --- package ---
cat > "$STAGE/documentation/packages/mrpeeps/SOURCE.txt" <<TEXT
Mr. Peeps! by Jon Yoder (DarkWyrm), enhanced for R5 Operating System. The
program is written again for R5 (MIT); the name and the idea are from
Mr. Peeps!, and so are the names of the fields in the files. The icon is the
one of Haiku's People (MIT).
Mr. Peeps!: ${MRPEEPS_URL}
R5's program and the build script: distro/ports/mrpeeps in
https://github.com/r5-operating-system/r5os
TEXT

cat > "$STAGE/.PackageInfo" <<TEXT
name			mrpeeps
version			${VER}-${REV}
architecture		x86_64
summary			"Address book for People files, enhanced for R5"
description		"Mr. Peeps keeps the people you know. You can:
- See a card of each person with only what is filled in
- Put people in one or more groups, and search
- Add a picture, birthdays, work addresses and notes
- Write a mail or open a website from the card
- Save people as vCard for your phone

Every person is a file, the same one that People and Mail use.

This version is enhanced for R5 Operating System."
packager		"R5 Operating System Contributors"
vendor			"R5 Operating System"
copyrights {
	"2003 Jon Yoder"
	"2005-2012 Haiku, Inc."
	"2026 R5 Operating System Contributors"
}
licenses {
	"MIT"
}
urls {
	"https://github.com/HaikuArchives/MrPeeps"
}
provides {
	mrpeeps = ${VER}
	app:MrPeeps = ${VER}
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
