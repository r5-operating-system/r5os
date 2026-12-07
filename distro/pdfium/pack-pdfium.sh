#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Pack libpdfium.a and PDFium's public headers as pdfium_devel, a
# build-only package. It is not in the image: no image list names it. jam
# links the PDF translator (distro/icons/pdf) against it.
#
#   develop/lib/libpdfium.a            PDFium with AGG, lcms2, OpenJPEG,
#                                      abseil, Highway, libyuv, HarfBuzz 14.2.0
#   develop/headers/pdfium/            PDFium's public/ headers
#   documentation/pdfium/              the licence texts of everything in
#                                      libpdfium.a
#
# Run after build-pdfium.sh. Writes
# distro/packages/x86_64/pdfium_devel-<v>.hpkg (not in git; published with
# scripts/publish-package.sh <file> pdfium).

set -e
HERE=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
ROOT=$(CDPATH= cd -- "$HERE/../.." && pwd)
. "$HERE/pins.sh"
P=$PDFIUM_WORK/pdfium
OUT=${PDFIUM_OUT:-$PDFIUM_WORK/out-x86_64}
PKG=$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package/package
VERSION=$PDFIUM_VERSION-1
STAGE=$PDFIUM_WORK/pkg-root
DEST=$ROOT/distro/packages/x86_64/pdfium_devel-$VERSION-x86_64.hpkg

test "$(git -C "$P" rev-parse HEAD)" = "$PDFIUM_COMMIT"
rm -rf "$STAGE"
mkdir -p "$STAGE/develop/lib" "$STAGE/develop/headers/pdfium" \
	"$STAGE/documentation/pdfium"
cp "$OUT/obj/libpdfium.a" "$STAGE/develop/lib/libpdfium.a"
"$CROSS/bin/x86_64-unknown-haiku-strip" --strip-debug \
	"$STAGE/develop/lib/libpdfium.a"
cp "$P"/public/*.h "$STAGE/develop/headers/pdfium/"
mkdir -p "$STAGE/develop/headers/pdfium/cpp"
cp "$P"/public/cpp/*.h "$STAGE/develop/headers/pdfium/cpp/"

D=$STAGE/documentation/pdfium
cp "$P/LICENSE" "$D/LICENSE"
cp "$P/AUTHORS" "$D/AUTHORS"
cp "$P/third_party/agg23/copying" "$D/LICENSE.agg23"
cp "$P/third_party/lcms/src/LICENSE" "$D/LICENSE.lcms2"
cp "$P/third_party/libopenjpeg/src/LICENSE" "$D/LICENSE.openjpeg"
cp "$P/third_party/abseil-cpp/LICENSE" "$D/LICENSE.abseil"
cp "$P/third_party/highway/src/LICENSE" "$D/LICENSE.highway"
cp "$P/third_party/libyuv/LICENSE" "$D/LICENSE.libyuv"
cp "$P/third_party/libyuv/PATENTS" "$D/PATENTS.libyuv"
cp "$P/third_party/fast_float/src/LICENSE-MIT" "$D/LICENSE.fast_float"
cp "$P/third_party/dragonbox/src/LICENSE-Boost" "$D/LICENSE.dragonbox"
cp "$P/third_party/harfbuzz/src/COPYING" "$D/LICENSE.harfbuzz"
# Licences Haiku does not ship in data/licenses travel in the package.
mkdir -p "$STAGE/data/licenses"
cp "$P/third_party/dragonbox/src/LICENSE-Boost" "$STAGE/data/licenses/Boost v1.0"
cp "$P/third_party/agg23/copying" "$STAGE/data/licenses/AGG 2.3"
cat > "$D/SOURCE.txt" <<EOF
PDFium $PDFIUM_BRANCH, commit $PDFIUM_COMMIT ($PDFIUM_DATE),
$PDFIUM_URL. Built by R5's recipe distro/pdfium
(github.com/r5-operating-system/r5os), which names every dependency
revision in pins.sh and carries every R5 change in distro/pdfium/patches
and distro/pdfium/gn. Not built in: V8, XFA, Skia, partition_alloc, brotli,
the Rust codecs. FreeType, ICU, zlib, libpng and libjpeg-turbo are the
system's (Haiku packages), not in this archive.
EOF

cat > "$STAGE/.PackageInfo" <<EOF
name			pdfium_devel
version			$VERSION
architecture		x86_64
summary			"PDFium $PDFIUM_BRANCH for the PDF translator (build only)"
description		"PDFium $PDFIUM_BRANCH commit $PDFIUM_COMMIT ($PDFIUM_DATE), AGG renderer, no V8 or XFA, static. Built by distro/pdfium. Linked only into the PDF translator; not installed in the image."
packager		"R5 Operating System <r5os@localhost>"
vendor			"R5 Operating System"
licenses {
	"BSD (3-clause)"
	"BSD (2-clause)"
	"MIT"
	"Apache v2"
	"Boost v1.0"
	"AGG 2.3"
}
copyrights {
	"2014 The PDFium Authors"
	"2002-2005 Maxim Shemanarev"
	"2023 Marti Maria Saguer"
	"2002-2014 Universite catholique de Louvain (UCL), Belgium, and the other OpenJPEG authors"
	"2017 The Abseil Authors"
	"2020 Google LLC (Highway)"
	"2011 The LibYuv Project Authors"
	"2021 The fast_float authors"
	"2020-2025 Junekey Jeon"
	"2010-2022 Google, Inc. and the other HarfBuzz authors"
}
provides {
	pdfium_devel = $VERSION
	devel:libpdfium = $PDFIUM_VERSION
}
requires {
	haiku >= r1~beta5_hrev57937_5-1
}
EOF

mkdir -p "$(dirname "$DEST")"
rm -f "$DEST"
"$PKG" create -C "$STAGE" "$DEST"
ls -l "$DEST"
