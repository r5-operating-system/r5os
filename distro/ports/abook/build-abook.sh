#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Build A-Book for R5: the programs in src/, with the icon of Haiku's Clock.
# What is different and why: README.md beside this script. Licences:
# docs/LICENSING.md, "A-Book".
#
# Run in WSL after a Haiku build that has this repository's libr5ui (it links
# the built libraries). Output: distro/packages/x86_64/a_book-<ver>-<rev>
# -x86_64.hpkg. Publishing follows distro/packages/README.md and needs the
# owner's OK.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
HAIKU=${HAIKU:-$HOME/r5os/haiku}
SRCROOT=${SRCROOT:-$HOME/r5os/abook-build}
OUT_DIR=${OUT_DIR:-$ROOT/distro/packages/x86_64}

# shellcheck source=distro/ports/abook/abook.ref
. <(tr -d '\r' < "$HERE/abook.ref")

# Above HaikuPorts' 1.1-5.
VER=${ABOOK_VERSION}.r5.1
REV=1
# The first R5 build whose libr5ui has BAboutPanel::SetVersionNote().
HAIKU_REQUIRES='haiku >= r1~beta6_r5_10121'

GEN="$HAIKU/generated.x86_64"
CROSS="$GEN/cross-tools-x86_64"
CXX="$CROSS/bin/x86_64-unknown-haiku-g++"
AR="$CROSS/bin/x86_64-unknown-haiku-ar"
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

for tool in "$CXX" "$AR" "$STRIP" "$READELF" "$PKG" "$RC" "$XRES" "$MIMESET" "$COLLECT" "$LINK"; do
	[[ -x "$tool" ]] || { echo "ERROR: missing $tool (build the Haiku tree first)" >&2; exit 1; }
done
for lib in "$REL/preferences/r5ui/libr5ui.so" "$REL/preferences/r5icons/libr5icons.so" \
		"$REL/kits/locale/liblocalestub.a" "$REL/kits/shared/libshared.a"; do
	[[ -e "$lib" ]] || { echo "ERROR: missing $lib (build the Haiku tree first)" >&2; exit 1; }
done

WORK="$SRCROOT/work"
STAGE="$SRCROOT/pkg"
APPS="$STAGE/apps/A-Book"
OUT="$OUT_DIR/a_book-${VER}-${REV}-x86_64.hpkg"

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
	-DABOOK_VERSION="\"$VER\"" -I"$WORK/src" -I"$WORK/r5"
	-I"$HAIKU/headers/private/interface" -I"$HAIKU/headers/private/shared"
	-ffile-prefix-map="$WORK/=" -ffile-prefix-map="$HAIKU/=")
export CXX WORK
printf '%s\n' "$WORK"/src/*.cpp \
	| xargs -P "$(nproc)" -I{} bash -c \
		'"$CXX" "${@:2}" -c -o "$WORK/obj/$(basename "$1" .cpp).o" "$1"' _ {} "${CXXFLAGS[@]}"

LIBDIRS=()
for dir in preferences/r5ui preferences/r5icons kits/tracker kits/interface \
		kits/locale kits/shared kits system/libroot; do
	LIBDIRS+=(-L"$REL/$dir" -Wl,-rpath-link,"$REL/$dir")
done
mkdir -p "$APPS" "$STAGE/data/deskbar/menu/Applications" \
	"$STAGE/documentation/packages/a_book"
# What more than one of the two programs uses; the linker takes what it
# needs.
SHARED=(Calendar.o DeskbarItem.o Store.o)
"$AR" rcs "$WORK/obj/libabook.a" "${SHARED[@]/#/$WORK/obj/}"

# program <file> <resources> <signature> <locales> <libraries> <sources>
# _APP_: Deskbar and Tracker load a program as an add-on, as with every
# program that Haiku builds.
program() {
	local file="$1" rdef="$2" signature="$3" locales="$4" libs="$5"
	shift 5
	# shellcheck disable=SC2086
	"$CXX" --sysroot="$CROSS/sysroot" -Wl,--no-undefined -Wl,-soname=_APP_ \
		-Wl,--as-needed "${LIBDIRS[@]}" -o "$APPS/$file" \
		"${@/#/$WORK/obj/}" "$WORK/obj/libabook.a" $libs -llocalestub -lshared -lbe
	"$STRIP" "$APPS/$file"
	"$RC" -o "$WORK/$file.rsrc" "$WORK/src/$rdef.rdef" "$WORK/$rdef.icons.rdef"
	"$XRES" -o "$APPS/$file" "$WORK/$file.rsrc"
	"$MIMESET" --mimedb "$MIMEDB" -f "$APPS/$file"

	# -P: collectcatkeys does not read past the line marks of a preprocessor
	local sources=("${@/%.o/.cpp}") keys language
	"$CXX" "${CXXFLAGS[@]}" -DB_COLLECTING_CATKEYS -E -P \
		"${sources[@]/#/$WORK/src/}" > "$WORK/$file.pre"
	"$COLLECT" -s "$signature" -w -o "$WORK/$file.en.catkeys" "$WORK/$file.pre"
	(( $(wc -l < "$WORK/$file.en.catkeys") > 2 )) \
		|| { echo "ERROR: the texts of $file were not found" >&2; exit 1; }
	mkdir -p "$WORK/no-locales" "$STAGE/data/locale/catalogs/$signature"
	python3 -I "$HERE/../bemines/make-catalogs.py" "$WORK/$file.en.catkeys" \
		"$WORK/no-locales" "$HERE/locales/$locales" "$WORK/catkeys/$file"
	for keys in "$WORK/catkeys/$file"/*.catkeys; do
		language="$(basename "$keys" .catkeys)"
		"$LINK" "$keys" -l "$language" -s "$signature" \
			-o "$STAGE/data/locale/catalogs/$signature/$language.catalog"
	done
}

# The old icon is a clock of 32 by 32 pixels; this is the one of Haiku.
tr -d '\r' < "$HAIKU/src/apps/clock/Clock.rdef" \
	| sed -n '/^resource vector_icon/,/^};/p' > "$WORK/ABook.icons.rdef"
(( $(grep -c '\$"' "$WORK/ABook.icons.rdef") > 5 )) \
	|| { echo "ERROR: the icon was not found" >&2; exit 1; }
cp "$WORK/ABook.icons.rdef" "$WORK/ABookDeskbar.icons.rdef"

program A-Book ABook x-a-book-application app "-lr5ui -lr5icons" \
	BookApp.o BookWindow.o DayPanel.o MonthView.o SideWindows.o WindowParts.o
program abook_deskbar ABookDeskbar x-vnd.R5-ABookDeskbar deskbar "-lr5ui" \
	ABookDeskbar.o
ln -s ../../../../apps/A-Book/A-Book "$STAGE/data/deskbar/menu/Applications/A-Book"

# --- checks on what was built ---
for file in "$APPS"/*; do
	if grep -qaF -e /boot/home -e "$HOME/" -e "$WORK" "$file"; then
		echo "ERROR: a fixed home folder or a path of the build computer is in $file" >&2
		exit 1
	fi
	needed="$("$READELF" -d "$file" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')"
	for lib in $needed; do
		case "$(basename "$file"):$lib" in
			*:libbe.so|*:libroot.so|*:libr5ui.so|*:libstdc++.so.*|*:libgcc_s.so.*) ;;
			A-Book:libr5icons.so) ;;
			*) echo "ERROR: unexpected library $lib in $file" >&2; exit 1 ;;
		esac
	done
done
symbols="$("$READELF" --dyn-syms -W "$APPS/abook_deskbar")"
for name in instantiate_deskbar_item \
		_ZN16ABookDeskbarItem11InstantiateEP8BMessage; do
	grep -q " GLOBAL .* $name\$" <<< "$symbols" \
		|| { echo "ERROR: $name is not exported" >&2; exit 1; }
done

# --- package ---
cat > "$STAGE/documentation/packages/a_book/SOURCE.txt" <<TEXT
A-Book by Maurice Michalski, enhanced for R5 Operating System. The programs
are written again for R5 (MIT); the name, the idea and the files with
appointments and settings are those of A-Book. The icon is the one of Haiku's
Clock (MIT).
A-Book: ${ABOOK_URL}
R5's programs and the build script: distro/ports/abook in
https://github.com/r5-operating-system/r5os
TEXT

cat > "$STAGE/.PackageInfo" <<TEXT
name			a_book
version			${VER}-${REV}
architecture		x86_64
summary			"Calendar with reminders, enhanced for R5"
description		"A-Book keeps your appointments. You can:
- See a whole month with what is planned in it
- Repeat something every week, month or year
- Get a reminder, from some minutes to a week before
- Give appointments a color

This version is enhanced for R5 Operating System."
packager		"R5 Operating System Contributors"
vendor			"R5 Operating System"
copyrights {
	"2002 Maurice Michalski"
	"1999-2010 Haiku, Inc."
	"2026 R5 Operating System Contributors"
}
licenses {
	"MIT"
}
urls {
	"https://github.com/HaikuArchives/A-Book"
}
provides {
	a_book = ${VER}
	app:A_Book = ${VER}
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
