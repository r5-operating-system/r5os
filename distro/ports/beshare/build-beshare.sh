#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Build BeShare for R5: Jeremy Friesner's BeShare 3.04 with R5's patch and
# R5's own files (src/). What is different and why: README.md beside this
# script. Licences: docs/LICENSING.md, "BeShare".
#
# The compiler flags, the package text and what is provided come from
# HaikuPorts' beshare-3.04 recipe (MIT, see beshare.ref). R5 leaves out its
# post-install script: it made links in /boot/home, which no person's
# programs look at in R5.
#
# Run in WSL after a Haiku build that has this repository's libr5ui (it links
# the built libraries). Output: distro/packages/x86_64/beshare-<ver>-<rev>
# -x86_64.hpkg and, beside it, the source archive. Publishing follows
# distro/packages/README.md and needs the owner's OK.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
HAIKU=${HAIKU:-$HOME/r5os/haiku}
SRCROOT=${SRCROOT:-$HOME/r5os/beshare-build}
OUT_DIR=${OUT_DIR:-$ROOT/distro/packages/x86_64}

# shellcheck source=distro/ports/beshare/beshare.ref
. <(tr -d '\r' < "$HERE/beshare.ref")

# Above HaikuPorts' 3.04-3 (a longer version with the same start is newer).
# The same text is in the program: R5_VERSION_STRING in the patch.
VER=${BESHARE_VERSION}.r5.1
REV=3
# The first R5 build whose libr5ui has BAboutPanel::SetVersionNote().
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
export LD_LIBRARY_PATH="$GEN/objects/linux/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in "$CC" "$CXX" "$STRIP" "$READELF" "$PKG" "$RC" "$XRES" "$MIMESET"; do
	[[ -x "$tool" ]] || { echo "ERROR: missing $tool (build the Haiku tree first)" >&2; exit 1; }
done
for lib in "$REL/preferences/r5ui/libr5ui.so" "$REL/preferences/r5icons/libr5icons.so" \
		"$REL/kits/interface/libcolumnlistview.a" "$REL/kits/shared/libshared.a"; do
	[[ -e "$lib" ]] || { echo "ERROR: missing $lib (build the Haiku tree first)" >&2; exit 1; }
done

ARCHIVE="$SRCROOT/$BESHARE_ZIP"
WORK="$SRCROOT/work"
STAGE="$SRCROOT/pkg"
OUT="$OUT_DIR/beshare-${VER}-${REV}-x86_64.hpkg"

# --- source: the archive by sha256, R5's patch, R5's own files ---
mkdir -p "$SRCROOT" "$OUT_DIR"
if ! echo "$BESHARE_SHA256  $ARCHIVE" | sha256sum -c --status 2>/dev/null; then
	curl -fL --retry 3 -o "$ARCHIVE" "$BESHARE_URL" \
		|| curl -fL --retry 3 -o "$ARCHIVE" "$BESHARE_URL_2"
fi
echo "$BESHARE_SHA256  $ARCHIVE" | sha256sum -c -

rm -rf "$WORK" "$STAGE"
mkdir -p "$WORK/r5"
# Python and not unzip, which is not on every build computer
python3 -I -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])' \
	"$ARCHIVE" "$WORK"
SRC="$WORK/BeShare"
APP="$SRC/source/beshare"
[[ -f "$APP/ShareWindow.cpp" ]] || { echo "ERROR: ShareWindow.cpp is not in the archive" >&2; exit 1; }

# Replaced by R5's libraries: Santa's Gift Bag (libsanta), the window with
# the splitters and the colour window.
rm -rf "$APP/santa" "$APP"/SplitPane.{cpp,h} "$APP"/ColorPicker.{cpp,h}
for p in "$HERE"/patches/*.patch; do
	tr -d '\r' < "$p" | patch -d "$SRC" -p1 --forward --batch --fuzz=0
done
for f in "$HERE"/src/*.cpp "$HERE"/src/*.h; do
	tr -d '\r' < "$f" > "$APP/$(basename "$f")"
done
# Copies of the public headers, so that no path of this computer is in the
# program.
cp "$ROOT"/distro/ui/*.h "$ROOT"/distro/icons/*.h "$WORK/r5/"

# --- build ---
make -C "$APP" -j"$(nproc)" OSTYPE=Haiku CC="$CC" CXX="$CXX" XRES=true MIMESET=true \
	CPPFLAGS="--sysroot=$CROSS/sysroot -D_BSD_SOURCE -DMUSCLE_64_BIT_PLATFORM -I$WORK/r5 -I$HAIKU/headers/private/interface -I$HAIKU/headers/private/shared -I$HAIKU/headers/private -ffile-prefix-map=$WORK/= -ffile-prefix-map=$HAIKU/=" \
	LFLAGS="--sysroot=$CROSS/sysroot -Wl,--no-undefined -L$REL/preferences/r5ui -L$REL/preferences/r5icons -L$REL/kits/tracker -L$REL/kits/interface -L$REL/kits/shared -L$REL/kits -L$REL/kits/network -L$REL/kits/translation -L$REL/system/libroot -Wl,-rpath-link,$REL/preferences/r5ui:$REL/preferences/r5icons:$REL/kits/tracker" \
	BeShare

mkdir -p "$STAGE/apps" "$STAGE/data/deskbar/menu/Applications" "$STAGE/data/licenses" \
	"$STAGE/documentation/packages/beshare"
cp "$APP/BeShare" "$STAGE/apps/BeShare"
"$STRIP" "$STAGE/apps/BeShare"
"$RC" -o "$WORK/BeShare.rsrc" "$APP/BeShare.rdef"
"$XRES" -o "$STAGE/apps/BeShare" "$WORK/BeShare.rsrc"
"$MIMESET" --mimedb "$MIMEDB" -f "$STAGE/apps/BeShare"
ln -s ../../../../apps/BeShare "$STAGE/data/deskbar/menu/Applications/BeShare"

# --- checks on what was built ---
if grep -qa "/boot/home" "$STAGE/apps/BeShare"; then
	echo "ERROR: a fixed home folder is in the program; every person has their own" >&2
	exit 1
fi
if grep -qaF -e "$HOME/" -e "$WORK" "$STAGE/apps/BeShare"; then
	echo "ERROR: a path of the build computer is in the program" >&2
	exit 1
fi
grep -qa "$VER" "$STAGE/apps/BeShare" \
	|| { echo "ERROR: the program does not say version $VER (R5_VERSION_STRING)" >&2; exit 1; }
needed="$("$READELF" -d "$STAGE/apps/BeShare" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')"
for lib in $needed; do
	case "$lib" in
		libbe.so|libnetwork.so|libroot.so|libtranslation.so|libr5ui.so|libr5icons.so|libstdc++.so.*|libgcc_s.so.*) ;;
		*) echo "ERROR: unexpected library $lib" >&2; exit 1 ;;
	esac
done

# --- package ---
cp -a "$SRC/documentation/." "$STAGE/documentation/packages/beshare/"
tr -d '\r' < "$HERE/LICENSE.beshare" > "$STAGE/data/licenses/BeShare"
tr -d '\r' < "$SRC/source/muscle/LICENSE.txt" > "$STAGE/data/licenses/MUSCLE"
# zlib's licence is the notice at the top of zlib.h
sed -n '/Copyright (C)/,/madler@/p' "$SRC/source/muscle/zlib/zlib/zlib.h" | tr -d '\r' \
	> "$STAGE/data/licenses/zlib (BeShare)"
for l in BeShare MUSCLE "zlib (BeShare)"; do
	[[ -s "$STAGE/data/licenses/$l" ]] || { echo "ERROR: licence $l is missing" >&2; exit 1; }
done
cat > "$STAGE/documentation/packages/beshare/SOURCE.txt" <<EOF
BeShare ${BESHARE_VERSION} by Jeremy Friesner, enhanced for R5 Operating System.
Archive: ${BESHARE_URL}
  sha256 ${BESHARE_SHA256}
R5's patch, R5's own files and the build script: distro/ports/beshare in
https://github.com/r5-operating-system/r5os
EOF

cat > "$STAGE/.PackageInfo" <<EOF
name			beshare
version			${VER}-${REV}
architecture		x86_64
summary			"Share files and chat, enhanced for R5"
description		"BeShare shares files and chats with other people on a BeShare server. You search for files, see their attributes, and download several at once; new files that match your search appear by themselves.

This version is enhanced for R5 Operating System. It has the look of R5, and every account keeps its own downloads, shared files and logs."
packager		"R5 Operating System Contributors"
vendor			"R5 Operating System"
copyrights {
	"1999-2012 Jeremy Friesner"
	"2000-2005 Level Control Systems (MUSCLE)"
	"1995-2005 Jean-loup Gailly and Mark Adler (zlib)"
	"2026 R5 Operating System Contributors"
}
licenses {
	"BeShare"
	"MUSCLE"
	"zlib (BeShare)"
	"MIT"
}
urls {
	"https://github.com/HaikuArchives/BeShare"
}
provides {
	beshare = ${VER}
	app:BeShare = ${VER}
}
requires {
	${HAIKU_REQUIRES}
}
EOF
if [[ -e "$STAGE/boot" ]]; then
	echo "ERROR: the package must not have an install script" >&2
	exit 1
fi

rm -f "$OUT"
"$PKG" create -C "$STAGE" "$OUT"
cp -f "$ARCHIVE" "$OUT_DIR/$BESHARE_ZIP"
"$PKG" list "$OUT"
echo "created $OUT"
sha256sum "$OUT" "$OUT_DIR/$BESHARE_ZIP"
