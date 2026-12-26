#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Build FilWip for R5: the program in src/, with the icon and the manual of
# FilWip 2.0.0 from its source archive.
# What is different and why: README.md beside this script. Licences:
# docs/LICENSING.md, "FilWip".
#
# The package text and what is provided come from HaikuPorts'
# filwip-2.0.0 recipe (MIT, see filwip.ref).
#
# Run in WSL after a Haiku build that has this repository's libr5ui (it links
# the built libraries). Output: distro/packages/x86_64/filwip-<ver>-<rev>
# -x86_64.hpkg and, beside it, the source archive. Publishing follows
# distro/packages/README.md and needs the owner's OK.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
HAIKU=${HAIKU:-$HOME/r5os/haiku}
SRCROOT=${SRCROOT:-$HOME/r5os/filwip-build}
OUT_DIR=${OUT_DIR:-$ROOT/distro/packages/x86_64}

# shellcheck source=distro/ports/filwip/filwip.ref
. <(tr -d '\r' < "$HERE/filwip.ref")

# Above HaikuPorts' 2.0.0-1 (a longer version with the same start is newer).
VER=${FILWIP_VERSION}.r5.1
REV=2
# The first R5 build whose libr5ui has BAboutPanel::SetVersionNote().
HAIKU_REQUIRES='haiku >= r1~beta6_r5_10121'

SIGNATURE=x-vnd.Ram-FilWip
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

ARCHIVE="$SRCROOT/FilWip-${FILWIP_VERSION}.tar.gz"
WORK="$SRCROOT/work"
STAGE="$SRCROOT/pkg"
OUT="$OUT_DIR/filwip-${VER}-${REV}-x86_64.hpkg"

# --- source: the archive by sha256, R5's own files ---
mkdir -p "$SRCROOT" "$OUT_DIR"
if ! echo "$FILWIP_SHA256  $ARCHIVE" | sha256sum -c --status 2>/dev/null; then
	curl -fL --retry 3 -o "$ARCHIVE" "$FILWIP_URL"
fi
echo "$FILWIP_SHA256  $ARCHIVE" | sha256sum -c -

rm -rf "$WORK" "$STAGE"
mkdir -p "$WORK/upstream" "$WORK/src" "$WORK/r5" "$WORK/obj"
tar -xzf "$ARCHIVE" -C "$WORK/upstream" --strip-components=1 --no-same-owner
UPSTREAM="$WORK/upstream"

for f in "$HERE"/src/*; do
	tr -d '\r' < "$f" > "$WORK/src/$(basename "$f")"
done
# Copies of the public headers, so that no path of this computer is in the
# program.
cp "$ROOT"/distro/ui/*.h "$ROOT"/distro/icons/*.h "$WORK/r5/"

# --- build ---
CXXFLAGS=(--sysroot="$CROSS/sysroot" -std=c++17 -O2 -Wall -Wextra -Werror
	-Wno-multichar -Wno-unused-parameter
	-DFILWIP_VERSION="\"$VER\"" -I"$WORK/src" -I"$WORK/r5"
	-I"$HAIKU/headers/private/interface" -I"$HAIKU/headers/private/shared"
	-ffile-prefix-map="$WORK/=" -ffile-prefix-map="$HAIKU/=")
export CXX WORK
printf '%s\n' "$WORK"/src/*.cpp \
	| xargs -P "$(nproc)" -I{} bash -c \
		'"$CXX" "${@:2}" -c -o "$WORK/obj/$(basename "$1" .cpp).o" "$1"' _ {} "${CXXFLAGS[@]}"

LIBDIRS=()
for dir in preferences/r5ui preferences/r5icons kits/tracker \
		kits/interface kits/locale kits/shared kits system/libroot; do
	LIBDIRS+=(-L"$REL/$dir" -Wl,-rpath-link,"$REL/$dir")
done
mkdir -p "$STAGE/apps/FilWip" "$STAGE/data/deskbar/menu/Applications" \
	"$STAGE/data/licenses" "$STAGE/data/locale/catalogs/$SIGNATURE" \
	"$STAGE/documentation/packages/filwip"
"$CXX" --sysroot="$CROSS/sysroot" -Wl,--no-undefined "${LIBDIRS[@]}" \
	-o "$STAGE/apps/FilWip/FilWip" "$WORK"/obj/*.o \
	-lr5ui -lr5icons -llocalestub -lshared -lbe
"$STRIP" "$STAGE/apps/FilWip/FilWip"

# --- the resources: R5's, with FilWip' own icon ---
tr -d '\r' < "$UPSTREAM/Source/FilWip.rdef" | sed -n '/^resource vector_icon/,/^};/p' > "$WORK/icon.rdef"
grep -q '^};' "$WORK/icon.rdef" || { echo "ERROR: the icon is not in FilWip.rdef" >&2; exit 1; }
"$RC" -o "$WORK/FilWip.rsrc" "$WORK/src/FilWip.rdef" "$WORK/icon.rdef"
"$XRES" -o "$STAGE/apps/FilWip/FilWip" "$WORK/FilWip.rsrc"
"$MIMESET" --mimedb "$MIMEDB" -f "$STAGE/apps/FilWip/FilWip"
ln -s ../../../../apps/FilWip/FilWip "$STAGE/data/deskbar/menu/Applications/FilWip"

# --- the translations ---
# -P: collectcatkeys does not read past the line marks of a preprocessor
"$CXX" "${CXXFLAGS[@]}" -DB_COLLECTING_CATKEYS -E -P "$WORK"/src/*.cpp > "$WORK/texts.pre"
"$COLLECT" -s "$SIGNATURE" -w -o "$WORK/en.catkeys" "$WORK/texts.pre"
(( $(wc -l < "$WORK/en.catkeys") > 30 )) || { echo "ERROR: the texts were not found" >&2; exit 1; }
mkdir "$WORK/catkeys"
python3 -I - "$WORK/en.catkeys" "$HERE/locales" "$WORK/catkeys" <<'PYTHON'
# locales/<language>.tsv: "English<tab>translation", escaped as in .catkeys.
import sys
from pathlib import Path

NAMES = {"de": "german", "fr": "french", "nl": "dutch; flemish"}
english, own, out = (Path(p) for p in sys.argv[1:4])
header, *rows = english.read_text(encoding="utf-8").splitlines()
signature, fingerprint = header.split("\t")[2:4]
rows = [row.split("\t")[:3] for row in rows if row]
for path in sorted(own.glob("*.tsv")):
    table = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        if line and not line.startswith("#"):
            text, translation = line.split("\t")
            if not any(row[0] == text for row in rows):
                raise SystemExit(f"{path}: FilWip has no text {text!r}")
            table[text] = translation
    for text in sorted({row[0] for row in rows} - set(table)):
        print(f"{path.stem}: stays English: {text}")
    lines = ["\t".join(("1", NAMES[path.stem], signature, fingerprint))]
    lines += ["\t".join((*row, table[row[0]])) for row in rows
        if row[0] in table]
    (out / f"{path.stem}.catkeys").write_text("\n".join(lines) + "\n",
        encoding="utf-8", newline="\n")
PYTHON
for keys in "$WORK"/catkeys/*.catkeys; do
	language="$(basename "$keys" .catkeys)"
	"$LINK" "$keys" -l "$language" -s "$SIGNATURE" \
		-o "$STAGE/data/locale/catalogs/$SIGNATURE/$language.catalog"
done

# --- checks on what was built ---
APP="$STAGE/apps/FilWip/FilWip"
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
		libbe.so|libroot.so|libr5ui.so|libr5icons.so|libstdc++.so.*|libgcc_s.so.*) ;;
		*) echo "ERROR: unexpected library $lib" >&2; exit 1 ;;
	esac
done

# --- package ---
cp "$UPSTREAM/License.txt" "$STAGE/data/licenses/FilWip"
# The licence wants the documentation kept as it is.
cp -R "$UPSTREAM/Docs" "$STAGE/documentation/packages/filwip/FilWip 2.0.0"
cat > "$STAGE/documentation/packages/filwip/SOURCE.txt" <<TEXT
FilWip ${FILWIP_VERSION} by Ramshankar and HaikuArchives, enhanced for R5
Operating System. This is a changed version, not a distribution of the
original author, who is not responsible or liable for it.
Archive: ${FILWIP_URL}
  sha256 ${FILWIP_SHA256}
R5's program and the build script: distro/ports/filwip in
https://github.com/r5-operating-system/r5os
TEXT

cat > "$STAGE/.PackageInfo" <<TEXT
name			filwip
version			${VER}-${REV}
architecture		x86_64
summary			"Clean up what programs leave behind, enhanced for R5"
description		"FilWip erases files you do not need: what is in the Trash, the caches of the app store and of WebPositive, cookies and histories. It says in plain words what each item is, and it only touches files that are yours.

This version is enhanced for R5 Operating System. It is a changed version, not a distribution of the original author, Ramshankar, who is not responsible or liable for it."
packager		"R5 Operating System Contributors"
vendor			"R5 Operating System"
copyrights {
	"2002-2003 Ramshankar"
	"The HaikuArchives Team"
	"2026 R5 Operating System Contributors"
}
licenses {
	"FilWip"
	"MIT"
}
urls {
	"https://github.com/HaikuArchives/FilWip"
}
provides {
	filwip = ${VER}
	app:FilWip = ${VER}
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
