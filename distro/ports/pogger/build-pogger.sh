#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Build Pogger for R5: the programs in src/, with the icons of Pogger from its
# source archive.
# What is different and why: README.md beside this script. Licences:
# docs/LICENSING.md, "Pogger".
#
# The package text and what is provided come from HaikuPorts'
# pogger-0.0.1~git recipe (MIT, see pogger.ref).
#
# Run in WSL after a Haiku build that has this repository's libr5ui (it links
# the built libraries). Output: distro/packages/x86_64/pogger-<ver>-<rev>
# -x86_64.hpkg and, beside it, the source archive. Publishing follows
# distro/packages/README.md and needs the owner's OK.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
HAIKU=${HAIKU:-$HOME/r5os/haiku}
SRCROOT=${SRCROOT:-$HOME/r5os/pogger-build}
OUT_DIR=${OUT_DIR:-$ROOT/distro/packages/x86_64}

# shellcheck source=distro/ports/pogger/pogger.ref
. <(tr -d '\r' < "$HERE/pogger.ref")

# Above HaikuPorts' 0.0.1~git-3.
VER=${POGGER_VERSION}.r5.1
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
		"$REL/kits/network/libnetservices/libnetservices.a" \
		"$REL/kits/locale/liblocalestub.a" "$REL/kits/shared/libshared.a"; do
	[[ -e "$lib" ]] || { echo "ERROR: missing $lib (build the Haiku tree first)" >&2; exit 1; }
done

ARCHIVE="$SRCROOT/Pogger-${POGGER_COMMIT}.tar.gz"
WORK="$SRCROOT/work"
STAGE="$SRCROOT/pkg"
APPS="$STAGE/apps/Pogger"
OUT="$OUT_DIR/pogger-${VER}-${REV}-x86_64.hpkg"

# --- source: the archive by sha256, R5's own files ---
mkdir -p "$SRCROOT" "$OUT_DIR"
if ! echo "$POGGER_SHA256  $ARCHIVE" | sha256sum -c --status 2>/dev/null; then
	curl -fL --retry 3 -o "$ARCHIVE" "$POGGER_URL"
fi
echo "$POGGER_SHA256  $ARCHIVE" | sha256sum -c -

rm -rf "$WORK" "$STAGE"
mkdir -p "$WORK/upstream" "$WORK/src" "$WORK/r5" "$WORK/obj"
tar -xzf "$ARCHIVE" -C "$WORK/upstream" --strip-components=1 --no-same-owner
UPSTREAM="$WORK/upstream"

copy() {
	local target="$1" file
	shift
	for file in "$@"; do
		tr -d '\r' < "$file" > "$target/$(basename "$file")"
	done
}
copy "$WORK/src" "$HERE"/src/*
# HTML to text is Sendan's, the XML reader the one that R5 has.
copy "$WORK/src" "$ROOT"/distro/apps/sendan/HtmlToText.{cpp,h} \
	"$ROOT"/distro/third_party/pugixml/*.{cpp,hpp}
# Copies of the public headers, so that no path of this computer is in the
# program.
copy "$WORK/r5" "$ROOT"/distro/ui/*.h "$ROOT"/distro/icons/*.h

# --- build ---
CXXFLAGS=(--sysroot="$CROSS/sysroot" -std=c++17 -O2 -Wall -Wextra -Werror
	-Wno-multichar -Wno-unused-parameter
	-DPOGGER_VERSION="\"$VER\"" -I"$WORK/src" -I"$WORK/r5"
	-I"$HAIKU/headers/private/interface" -I"$HAIKU/headers/private/shared"
	-I"$HAIKU/headers/private/netservices"
	-ffile-prefix-map="$WORK/=" -ffile-prefix-map="$HAIKU/=")
export CXX WORK
printf '%s\n' "$WORK"/src/*.cpp \
	| xargs -P "$(nproc)" -I{} bash -c \
		'"$CXX" "${@:2}" -c -o "$WORK/obj/$(basename "$1" .cpp).o" "$1"' _ {} "${CXXFLAGS[@]}"

LIBDIRS=()
for dir in preferences/r5ui preferences/r5icons kits/tracker kits/interface \
		kits/locale kits/shared kits/network kits/network/libnetapi/ssl \
		kits/network/libnetservices kits system/libroot; do
	LIBDIRS+=(-L"$REL/$dir" -Wl,-rpath-link,"$REL/$dir")
done
mkdir -p "$APPS" "$STAGE/data/deskbar/menu/Applications" \
	"$STAGE/documentation/packages/pogger" \
	"$STAGE/boot/post-install"
# What more than one of the three programs uses; the linker takes what it
# needs.
SHARED=(DeskbarItem.o FeedParser.o HtmlToText.o Settings.o Store.o pugixml.o)
"$AR" rcs "$WORK/obj/libpogger.a" "${SHARED[@]/#/$WORK/obj/}"

# program <file> <resources> <signature> <locales> <libraries> <sources>
# _APP_: Deskbar and Tracker load a program as an add-on, as with every
# program that Haiku builds.
program() {
	local file="$1" rdef="$2" signature="$3" locales="$4" libs="$5"
	shift 5
	# shellcheck disable=SC2086
	"$CXX" --sysroot="$CROSS/sysroot" -Wl,--no-undefined -Wl,-soname=_APP_ \
		-Wl,--as-needed "${LIBDIRS[@]}" -o "$APPS/$file" \
		"${@/#/$WORK/obj/}" "$WORK/obj/libpogger.a" $libs -llocalestub -lshared -lbe
	"$STRIP" "$APPS/$file"
	"$RC" -o "$WORK/$file.rsrc" "$WORK/src/$rdef.rdef" "$WORK/$rdef.icons.rdef"
	"$XRES" -o "$APPS/$file" "$WORK/$file.rsrc"
	"$MIMESET" --mimedb "$MIMEDB" -f "$APPS/$file"

	# -P: collectcatkeys does not read past the line marks of a preprocessor
	local sources=("${@/%.o/.cpp}") keys language
	"$CXX" "${CXXFLAGS[@]}" -DB_COLLECTING_CATKEYS -E -P \
		"${sources[@]/#/$WORK/src/}" > "$WORK/$file.pre"
	"$COLLECT" -s "$signature" -w -o "$WORK/$file.en.catkeys" "$WORK/$file.pre"
	(( $(wc -l < "$WORK/$file.en.catkeys") > 4 )) \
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

# --- the icons of Pogger ---
# Haiku's own, and one that Pogger's author made of two of those. The names of
# the file types are what the MIME kit looks for (AppFileInfo.cpp).
icon() {
	tr -d '\r' < "$UPSTREAM/img/icons/$1.rdef" | sed "s|^resource.*'VICN'|$2 #'VICN'|"
}
tr -d '\r' < "$UPSTREAM/img/icons/PoggerIcon.rdef" > "$WORK/PoggerUpdater.icons.rdef"
cp "$WORK/PoggerUpdater.icons.rdef" "$WORK/PoggerDeskbar.icons.rdef"
{
	cat "$WORK/PoggerUpdater.icons.rdef"
	icon FeedIcon 'resource(1, "BEOS:L:application/x-feed-source")'
	icon EntryIcon 'resource(2, "BEOS:L:application/x-feed-entry")'
} > "$WORK/Pogger.icons.rdef"
(( $(grep -c '^resource' "$WORK/Pogger.icons.rdef") == 3 \
	&& $(grep -c 'BEOS:L:application' "$WORK/Pogger.icons.rdef") == 2 )) \
	|| { echo "ERROR: the icons are not what they were" >&2; exit 1; }

program Pogger Pogger x-vnd.Pogger app "-lr5ui -lr5icons -ltracker" \
	PoggerApp.o PoggerWindow.o ReadingPane.o SideWindows.o WindowParts.o
program PoggerUpdater PoggerUpdater x-vnd.PoggerDaemon updater \
	"-lnetservices -lbnetapi -lnetwork -lr5ui" Updater.o
program pogger_deskbar PoggerDeskbar x-vnd.R5-PoggerDeskbar deskbar \
	"-lr5ui" PoggerDeskbar.o
ln -s ../../../../apps/Pogger/Pogger "$STAGE/data/deskbar/menu/Applications/Pogger"

# --- checks on what was built ---
for file in "$APPS"/*; do
	# Settings.cpp names the folder of Pogger 0.0.1, to leave it.
	if grep -aoE '/boot/home[[:print:]]*' "$file" | grep -qvx '/boot/home/feeds'; then
		echo "ERROR: a fixed home folder is in $file; every person has their own" >&2
		exit 1
	fi
	if grep -qaF -e "$HOME/" -e "$WORK" "$file"; then
		echo "ERROR: a path of the build computer is in $file" >&2
		exit 1
	fi
	needed="$("$READELF" -d "$file" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')"
	for lib in $needed; do
		case "$(basename "$file"):$lib" in
			*:libbe.so|*:libroot.so|*:libr5ui.so|*:libstdc++.so.*|*:libgcc_s.so.*) ;;
			Pogger:libtracker.so|Pogger:libr5icons.so) ;;
			PoggerUpdater:libbnetapi.so|PoggerUpdater:libnetwork.so) ;;
			# Deskbar loads its item: nothing of the network in there.
			*) echo "ERROR: unexpected library $lib in $file" >&2; exit 1 ;;
		esac
	done
done
symbols="$("$READELF" --dyn-syms -W "$APPS/pogger_deskbar")"
for name in instantiate_deskbar_item \
		_ZN17PoggerDeskbarItem11InstantiateEP8BMessage; do
	grep -q " GLOBAL .* $name\$" <<< "$symbols" \
		|| { echo "ERROR: $name is not exported" >&2; exit 1; }
done

# --- package ---
# Tracker finds articles by these with an index, and only root can make one.
cat > "$STAGE/boot/post-install/pogger_indexes.sh" <<'SCRIPT'
#!/bin/sh
# An index that is there already stays as it is. The disk is named, because
# mkindex otherwise takes the one of the folder this script is started in.
for name in name source status; do
	mkindex -d /boot -t string "Feed:$name" 2>/dev/null
done
mkindex -d /boot -t time "Feed:when" 2>/dev/null
exit 0
SCRIPT
chmod 755 "$STAGE/boot/post-install/pogger_indexes.sh"
# Haiku has no file with the Open Tracker License, so the package brings it. The
# text is the first comment of the file that is under it.
mkdir -p "$STAGE/data/licenses"
tr -d '\r' < "$ROOT/distro/apps/sendan/HtmlToText.cpp" \
	| sed -n '2,/^\*\/$/p' | sed '$d' > "$STAGE/data/licenses/Open Tracker License"
grep -q "Permission is hereby granted" "$STAGE/data/licenses/Open Tracker License" \
	|| { echo "ERROR: the Open Tracker License is missing" >&2; exit 1; }
cat > "$STAGE/documentation/packages/pogger/SOURCE.txt" <<TEXT
Pogger by Jaidyn Levesque, enhanced for R5 Operating System. The programs are
written again for R5 (MIT). The icons are from Pogger, which has them from
Haiku (MIT). Reading HTML is from Haiku Mail (Open Tracker License), reading
XML is pugixml by Arseny Kapoulkine (MIT).
Archive: ${POGGER_URL}
  sha256 ${POGGER_SHA256}
R5's programs and the build script: distro/ports/pogger in
https://github.com/r5-operating-system/r5os
TEXT
tr -d '\r' < "$ROOT/distro/third_party/pugixml/LICENSE.md" \
	> "$STAGE/documentation/packages/pogger/pugixml.txt"

cat > "$STAGE/.PackageInfo" <<TEXT
name			pogger
version			${VER}-${REV}
architecture		x86_64
summary			"Reader for RSS and Atom feeds, enhanced for R5"
description		"Pogger gets the news of websites that have a feed. You can:
- Read the articles in its window, or open them in your web browser
- Add a feed with only the address of the website
- See what you did not read yet, and search
- Let it look for new articles while you do something else

Every article is a file, so Tracker can show and find them as well.

This version is enhanced for R5 Operating System."
packager		"R5 Operating System Contributors"
vendor			"R5 Operating System"
copyrights {
	"2020-2022 Jaidyn Levesque"
	"2006-2025 Arseny Kapoulkine"
	"1991-2001 Be Incorporated"
	"2026 R5 Operating System Contributors"
}
licenses {
	"MIT"
	"Open Tracker License"
}
urls {
	"https://github.com/JadedCtrl/Pogger"
}
provides {
	pogger = ${VER}
	app:Pogger = ${VER}
}
requires {
	${HAIKU_REQUIRES}
}
post-install-scripts {
	"boot/post-install/pogger_indexes.sh"
}
TEXT
rm -f "$OUT"
"$PKG" create -C "$STAGE" "$OUT"
cp -f "$ARCHIVE" "$OUT_DIR/"
"$PKG" list "$OUT"
echo "created $OUT"
sha256sum "$OUT" "$OUT_DIR/$(basename "$ARCHIVE")"
