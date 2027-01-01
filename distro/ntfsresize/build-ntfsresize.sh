#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Cross-build ntfsresize from NTFS-3G 2026.11.30 (the version R5's NTFS
# driver already carries) and pack it as the package ntfsresize, for the
# installer's "Install next to Windows" (docs/design/INSTALLER.md, step 4).
#
# ntfsresize and libntfs-3g are GPL-2.0-or-later. They stay a separate
# program: the installer (MIT) starts /bin/ntfsresize and reads its output
# (distro/rest/src/apps/installer/NtfsResize.cpp); nothing of NTFS-3G is
# linked into R5 code. Licence report: docs/LICENSING.md, "ntfsresize".
#
# The source is the upstream tarball, unmodified, fetched by sha256 (the
# same tarball as the NTFS driver update, docs/changelog/2026-W49.md). The
# only R5 file in the build is haiku-compat.h (MIT, three macros), forced
# in with -include. libntfs-3g is linked statically, so the package has one
# file in bin.
#
# Run in WSL after a Haiku build (it needs the cross tools and libroot).
# Output: distro/packages/x86_64/ntfsresize-<ver>-<rev>-x86_64.hpkg and,
# beside it, the source tarball, which is published in the same GitHub
# Release (GPL-2.0 section 3: the source at the same place as the binary).
# Publishing follows distro/packages/README.md and needs the owner's OK.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
HAIKU=${HAIKU:-$HOME/r5os/haiku}
SRCROOT=${SRCROOT:-$HOME/r5os/ntfsresize-build}

VER=2026.11.30
REV=1
TARBALL_NAME="ntfs-3g_ntfsprogs-${VER}.tgz"
TARBALL="$SRCROOT/$TARBALL_NAME"
URL="https://tuxera.com/opensource/${TARBALL_NAME}"
SHA=ef7162b8a94dc1a718d6e1e035345ae5ab96e8fa662b08ffccf06dd46baded43

PRISTINE="$SRCROOT/ntfs-3g-${VER}"
WORK="$SRCROOT/build"
STAGE="$SRCROOT/ntfsresize-pkg"
OUT_DIR="$ROOT/distro/packages/x86_64"
OUT="$OUT_DIR/ntfsresize-${VER}-${REV}-x86_64.hpkg"

CROSS="$HAIKU/generated.x86_64/cross-tools-x86_64/bin"
TRIPLET=x86_64-unknown-haiku
CC="$CROSS/$TRIPLET-gcc"
AR="$CROSS/$TRIPLET-ar"
RANLIB="$CROSS/$TRIPLET-ranlib"
STRIP="$CROSS/$TRIPLET-strip"
READELF="$CROSS/$TRIPLET-readelf"
REL="$HAIKU/generated.x86_64/objects/haiku/x86_64/release"
PKG="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package/package"

for tool in "$CC" "$AR" "$RANLIB" "$STRIP" "$READELF" "$PKG"; do
	if [[ ! -x "$tool" ]]; then
		echo "ERROR: missing $tool (build the Haiku tree first)" >&2
		exit 1
	fi
done

fetch() {
	local url="$1" file="$2" sha="$3"
	if ! echo "$sha  $file" | sha256sum -c --status 2>/dev/null; then
		curl -fL --retry 3 -o "$file" "$url"
	fi
	echo "$sha  $file" | sha256sum -c -
}

mkdir -p "$SRCROOT" "$OUT_DIR"
fetch "$URL" "$TARBALL" "$SHA"
rm -rf "$PRISTINE"
tar -xzf "$TARBALL" -C "$SRCROOT"
[[ -f "$PRISTINE/ntfsprogs/ntfsresize.c" ]] \
	|| { echo "ERROR: ntfsresize.c missing in the tarball" >&2; exit 1; }

# --- configure: ntfsprogs only, no FUSE driver, no crypto, static ---
rm -rf "$WORK"
mkdir -p "$WORK"
(
	cd "$WORK"
	CC="$CC" AR="$AR" RANLIB="$RANLIB" \
	CPPFLAGS="-include $ROOT/distro/ntfsresize/haiku-compat.h" \
	CFLAGS="-O2 -fmacro-prefix-map=$PRISTINE/= -fdebug-prefix-map=$PRISTINE/=" \
	LDFLAGS="-L$REL/system/libroot" \
	"$PRISTINE/configure" \
		--host="$TRIPLET" \
		--prefix=/boot/system \
		--disable-ntfs-3g \
		--enable-ntfsprogs \
		--disable-crypto \
		--disable-extras \
		--disable-quarantined \
		--disable-shared \
		--enable-static \
		--disable-ldconfig \
		--disable-mtab \
		--disable-posix-acls \
		--disable-xattr-mappings \
		--without-uuid \
		--without-hd
)

# FUSE, crypto, uuid and hd must be off (they would pull in more licences
# or libraries).
for unwanted in HAVE_FUSE ENABLE_CRYPTO ENABLE_UUID ENABLE_HD FUSE_INTERNAL; do
	if grep -q "^#define $unwanted 1" "$WORK/config.h"; then
		echo "ERROR: $unwanted is on in config.h" >&2
		exit 1
	fi
done

make -C "$WORK/libntfs-3g" -j"$(nproc)"
make -C "$WORK/ntfsprogs" -j"$(nproc)" ntfsresize
BIN="$WORK/ntfsprogs/ntfsresize"
[[ -x "$BIN" ]] || { echo "ERROR: ntfsresize not built" >&2; exit 1; }
"$STRIP" "$BIN"

# --- checks on what was built ---
if grep -aq "/home/" "$BIN"; then
	echo "ERROR: host build path leaked into ntfsresize" >&2
	exit 1
fi
needed="$("$READELF" -d "$BIN" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | sort | tr '\n' ' ')"
echo "ntfsresize NEEDED: $needed"
for lib in $needed; do
	case "$lib" in
		libroot.so|libgcc_s.so.1) ;;
		*) echo "ERROR: unexpected NEEDED $lib (libntfs-3g must be static)" >&2; exit 1 ;;
	esac
done
# The texts the installer reads (NtfsResize.cpp) must be in the program.
for text in "percent completed" "The read-only test run ended successfully." \
		"Successfully resized NTFS on device" "Minsize (in MB):" \
		"Are you sure you want to proceed" \
		"Schedule chkdsk for NTFS consistency check"; do
	grep -aq "$text" "$BIN" || { echo "ERROR: \"$text\" not in ntfsresize" >&2; exit 1; }
done

# --- package ---
rm -rf "$STAGE"
mkdir -p "$STAGE/bin" "$STAGE/data/licenses" \
	"$STAGE/documentation/man/man8" "$STAGE/documentation/packages/ntfsresize"
cp -a "$BIN" "$STAGE/bin/"
cp -f "$PRISTINE/COPYING" "$STAGE/data/licenses/ntfs-3g"
if [[ -f "$WORK/ntfsprogs/ntfsresize.8" ]]; then
	cp -f "$WORK/ntfsprogs/ntfsresize.8" "$STAGE/documentation/man/man8/"
fi
cp -f "$PRISTINE/AUTHORS" "$PRISTINE/CREDITS" "$STAGE/documentation/packages/ntfsresize/"
cat > "$STAGE/documentation/packages/ntfsresize/SOURCE.txt" <<EOF
ntfsresize is part of NTFS-3G ${VER} (ntfsprogs), GPL-2.0-or-later.
Built unmodified from ${URL}
  sha256 ${SHA}
The same tarball is an asset of the GitHub Release
pkg-ntfsresize-${VER}-${REV} of https://github.com/r5-operating-system/r5os,
next to this package. Recipe: distro/ntfsresize/build-ntfsresize.sh in that
repository; the only R5 file in the build is distro/ntfsresize/haiku-compat.h
(MIT), forced into each source file with -include.
EOF
cat > "$STAGE/.PackageInfo" <<EOF
name			ntfsresize
version			${VER}-${REV}
architecture		x86_64
summary			"Resize an NTFS volume without losing data"
description		"ntfsresize from NTFS-3G ${VER} (ntfsprogs). The R5 installer starts it to make room for R5 next to Windows."
packager		"R5OS <r5os@localhost>"
vendor			"R5OS"
copyrights {
	"2002-2006 Szabolcs Szakacsits"
	"2002-2005 Anton Altaparmakov"
	"2002-2003 Richard Russon"
	"2007 Yura Pakhuchiy"
	"2011-2018 Jean-Pierre Andre"
}
licenses {
	"ntfs-3g"
}
provides {
	ntfsresize = ${VER}
	cmd:ntfsresize = ${VER}
}
requires {
	haiku
}
EOF

rm -f "$OUT"
"$PKG" create -C "$STAGE" "$OUT"
cp -f "$TARBALL" "$OUT_DIR/$TARBALL_NAME"
sha256sum "$OUT" "$OUT_DIR/$TARBALL_NAME"
echo "Built $OUT. Publish both files (owner's OK first):"
echo "  scripts/publish-package.sh $OUT image"
echo "  gh release upload pkg-ntfsresize-${VER}-${REV} $OUT_DIR/$TARBALL_NAME"
