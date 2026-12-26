#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Build TakeNotes for R5: the program in src/, with the icons of TakeNotes from
# its source archive.
# What is different and why: README.md beside this script. Licences:
# docs/LICENSING.md, "TakeNotes".
#
# The package text and what is provided come from HaikuPorts'
# takenotes-1.0.1~git recipe (MIT, see takenotes.ref).
#
# Run in WSL after a Haiku build that has this repository's libr5ui (it links
# the built libraries). Output: distro/packages/x86_64/takenotes-<ver>-<rev>
# -x86_64.hpkg and, beside it, the source archive. Publishing follows
# distro/packages/README.md and needs the owner's OK.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
HAIKU=${HAIKU:-$HOME/r5os/haiku}
SRCROOT=${SRCROOT:-$HOME/r5os/takenotes-build}
OUT_DIR=${OUT_DIR:-$ROOT/distro/packages/x86_64}

# shellcheck source=distro/ports/takenotes/takenotes.ref
. <(tr -d '\r' < "$HERE/takenotes.ref")

# Above HaikuPorts' 1.0.1~git-2. The program itself says 1.5.0.
VER=${TAKENOTES_VERSION}.r5.1
REV=1
# The first R5 build whose libr5ui has BAboutPanel::SetVersionNote().
HAIKU_REQUIRES='haiku >= r1~beta6_r5_10121'

SIGNATURE=x-vnd.ccc-TakeNotes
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
		"$REL/libs/r5storage/libr5storage.so" "$REL/kits/locale/liblocalestub.a" \
		"$REL/kits/shared/libshared.a"; do
	[[ -e "$lib" ]] || { echo "ERROR: missing $lib (build the Haiku tree first)" >&2; exit 1; }
done

ARCHIVE="$SRCROOT/TakeNotes-${TAKENOTES_COMMIT}.tar.gz"
WORK="$SRCROOT/work"
STAGE="$SRCROOT/pkg"
OUT="$OUT_DIR/takenotes-${VER}-${REV}-x86_64.hpkg"

# --- source: the archive by sha256, R5's own files ---
mkdir -p "$SRCROOT" "$OUT_DIR"
if ! echo "$TAKENOTES_SHA256  $ARCHIVE" | sha256sum -c --status 2>/dev/null; then
	curl -fL --retry 3 -o "$ARCHIVE" "$TAKENOTES_URL"
fi
echo "$TAKENOTES_SHA256  $ARCHIVE" | sha256sum -c -

rm -rf "$WORK" "$STAGE"
mkdir -p "$WORK/upstream" "$WORK/src" "$WORK/r5" "$WORK/obj"
tar -xzf "$ARCHIVE" -C "$WORK/upstream" --strip-components=1 --no-same-owner
UPSTREAM="$WORK/upstream"

for f in "$HERE"/src/*; do
	tr -d '\r' < "$f" > "$WORK/src/$(basename "$f")"
done
# The calendar of Sendan's "Send later".
for f in DateTimeView.cpp DateTimeView.h; do
	tr -d '\r' < "$ROOT/distro/apps/sendan/$f" > "$WORK/src/$f"
done
# Copies of the public headers, so that no path of this computer is in the
# program.
cp "$ROOT"/distro/ui/*.h "$ROOT"/distro/icons/*.h \
	"$ROOT"/distro/storage/*.h "$WORK/r5/"

# --- build ---
CXXFLAGS=(--sysroot="$CROSS/sysroot" -std=c++17 -O2 -Wall -Wextra -Werror
	-Wno-multichar -Wno-unused-parameter
	-DTAKENOTES_VERSION="\"$VER\"" -I"$WORK/src" -I"$WORK/r5"
	-I"$HAIKU/headers/private/interface" -I"$HAIKU/headers/private/shared"
	-ffile-prefix-map="$WORK/=" -ffile-prefix-map="$HAIKU/=")
export CXX WORK
printf '%s\n' "$WORK"/src/*.cpp \
	| xargs -P "$(nproc)" -I{} bash -c \
		'"$CXX" "${@:2}" -c -o "$WORK/obj/$(basename "$1" .cpp).o" "$1"' _ {} "${CXXFLAGS[@]}"

LIBDIRS=()
for dir in preferences/r5ui preferences/r5icons libs/r5storage kits/tracker \
		kits/interface kits/locale kits/shared kits system/libroot; do
	LIBDIRS+=(-L"$REL/$dir" -Wl,-rpath-link,"$REL/$dir")
done
mkdir -p "$STAGE/apps/TakeNotes" "$STAGE/data/deskbar/menu/Applications" \
	"$STAGE/data/locale/catalogs/$SIGNATURE" \
	"$STAGE/documentation/packages/takenotes" \
	"$STAGE/boot/post-install"
# _APP_: Deskbar and Tracker load the program as an add-on, as with every
# program that Haiku builds.
"$CXX" --sysroot="$CROSS/sysroot" -Wl,--no-undefined -Wl,-soname=_APP_ "${LIBDIRS[@]}" \
	-o "$STAGE/apps/TakeNotes/TakeNotes" "$WORK"/obj/*.o \
	-lr5ui -lr5icons -lr5storage -ltracker -llocalestub -lshared -lbe
"$STRIP" "$STAGE/apps/TakeNotes/TakeNotes"

# --- the resources: R5's, with the icons of TakeNotes ---
# The second icon is that of a note; the name and the number are what the MIME
# kit looks for (AppFileInfo.cpp).
tr -d '\r' < "$UPSTREAM/source/TakeNotes.rdef" | sed -n \
	-e '/^resource vector_icon/,/^};/p' \
	-e '/^resource(2,"BEOS:application\/takenotes")/,/^};/p' \
	| sed 's|^resource(2,"BEOS:application/takenotes")|resource(0, "BEOS:L:application/takenotes")|' \
	> "$WORK/icon.rdef"
(( $(grep -c '^};' "$WORK/icon.rdef") == 2 && $(grep -c '^resource' "$WORK/icon.rdef") == 2 )) \
	|| { echo "ERROR: the two icons are not in TakeNotes.rdef" >&2; exit 1; }
"$RC" -o "$WORK/TakeNotes.rsrc" "$WORK/src/TakeNotes.rdef" "$WORK/icon.rdef"
"$XRES" -o "$STAGE/apps/TakeNotes/TakeNotes" "$WORK/TakeNotes.rsrc"
"$MIMESET" --mimedb "$MIMEDB" -f "$STAGE/apps/TakeNotes/TakeNotes"
ln -s ../../../../apps/TakeNotes/TakeNotes "$STAGE/data/deskbar/menu/Applications/TakeNotes"

# --- the translations ---
# -P: collectcatkeys does not read past the line marks of a preprocessor
"$CXX" "${CXXFLAGS[@]}" -DB_COLLECTING_CATKEYS -E -P "$WORK"/src/*.cpp > "$WORK/texts.pre"
"$COLLECT" -s "$SIGNATURE" -w -o "$WORK/en.catkeys" "$WORK/texts.pre"
(( $(wc -l < "$WORK/en.catkeys") > 30 )) || { echo "ERROR: the texts were not found" >&2; exit 1; }
# Only R5's: the German file of TakeNotes 1.5 is in English.
mkdir "$WORK/no-locales"
python3 -I "$HERE/../bemines/make-catalogs.py" "$WORK/en.catkeys" "$WORK/no-locales" \
	"$HERE/locales" "$WORK/catkeys"
for keys in "$WORK"/catkeys/*.catkeys; do
	language="$(basename "$keys" .catkeys)"
	"$LINK" "$keys" -l "$language" -s "$SIGNATURE" \
		-o "$STAGE/data/locale/catalogs/$SIGNATURE/$language.catalog"
done

# --- checks on what was built ---
APP="$STAGE/apps/TakeNotes/TakeNotes"
if grep -qa "/boot/home" "$APP"; then
	echo "ERROR: a fixed home folder is in the program; every person has their own" >&2
	exit 1
fi
if grep -qaF -e "$HOME/" -e "$WORK" "$APP"; then
	echo "ERROR: a path of the build computer is in the program" >&2
	exit 1
fi
needed="$("$READELF" -d "$APP" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')"
for lib in $needed; do
	case "$lib" in
		libbe.so|libroot.so|libtracker.so|libr5ui.so|libr5icons.so|libr5storage.so|libstdc++.so.*|libgcc_s.so.*) ;;
		*) echo "ERROR: unexpected library $lib" >&2; exit 1 ;;
	esac
done

# What Deskbar and Tracker look up in it.
symbols="$("$READELF" --dyn-syms -W "$APP")"
for name in instantiate_deskbar_item _ZN11DeskbarItem11InstantiateEP8BMessage \
		_ZN8NoteView11InstantiateEP8BMessage; do
	grep -q " GLOBAL .* $name\$" <<< "$symbols" \
		|| { echo "ERROR: $name is not exported" >&2; exit 1; }
done

# --- package ---
# Tracker searches for the tags with an index, and only root can make one.
cat > "$STAGE/boot/post-install/takenotes_indexes.sh" <<'SCRIPT'
#!/bin/sh
# An index that is there already stays as it is. The disk is named, because
# mkindex otherwise takes the one of the folder this script is started in.
for tag in tagone tagtwo tagthree; do
	mkindex -d /boot -t string "TAKENOTES:$tag" 2>/dev/null
done
exit 0
SCRIPT
chmod 755 "$STAGE/boot/post-install/takenotes_indexes.sh"
cat > "$STAGE/documentation/packages/takenotes/SOURCE.txt" <<TEXT
TakeNotes by Ilio Catallo, Stefano Celentano, Eleonora Ciceri and
HaikuArchives, enhanced for R5 Operating System. The program is written again
for R5 (MIT). The icons, by Meanwhile, are from TakeNotes (GPL version 2),
so the package as a whole is under the GPL version 2.
Archive: ${TAKENOTES_URL}
  sha256 ${TAKENOTES_SHA256}
R5's program and the build script: distro/ports/takenotes in
https://github.com/r5-operating-system/r5os
TEXT

cat > "$STAGE/.PackageInfo" <<TEXT
name			takenotes
version			${VER}-${REV}
architecture		x86_64
summary			"Sticky notes for the desktop, enhanced for R5"
description		"With TakeNotes you can:
- Write a note, which is saved while you type
- Change the font, the size and the colors, and make lists
- Give a note another color
- Put a note on the desktop
- Let a note belong to a program
- Tag a note, so that Tracker finds it
- Set an alarm

This version is enhanced for R5 Operating System."
packager		"R5 Operating System Contributors"
vendor			"R5 Operating System"
copyrights {
	"2009 Ilio Catallo, Stefano Celentano, Eleonora Ciceri"
	"2026 R5 Operating System Contributors"
}
licenses {
	"GNU GPL v2"
	"MIT"
}
urls {
	"https://github.com/HaikuArchives/TakeNotes"
}
provides {
	takenotes = ${VER}
	app:TakeNotes = ${VER}
}
requires {
	${HAIKU_REQUIRES}
}
post-install-scripts {
	"boot/post-install/takenotes_indexes.sh"
}
TEXT
rm -f "$OUT"
"$PKG" create -C "$STAGE" "$OUT"
cp -f "$ARCHIVE" "$OUT_DIR/"
"$PKG" list "$OUT"
echo "created $OUT"
sha256sum "$OUT" "$OUT_DIR/$(basename "$ARCHIVE")"
