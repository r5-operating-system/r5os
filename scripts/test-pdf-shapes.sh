#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of the shapes PDF Writer draws (#5881). It builds the real
# DrawShape.cpp, SubPath.cpp, Bezier.cpp and line path builder, and the real
# functions named below out of PDFWriter.cpp, against the small stand-ins in
# scripts/pdf-shapes-host, and compares the coordinates in the page with where
# app_server draws the same shape. Run it in WSL. Its last line is
# "pdf_shapes_test: ok" when all passed.
set -eu
cd "$(dirname "$0")/.."
source=distro/print/pdfwriter
host=scripts/pdf-shapes-host
picture=distro/rest/src/servers/app/ServerPicture.cpp

# What the test takes for the units of a picture. When app_server records
# them in another way, the test must change too.
grep -qF 'WriteSetFontShear((font.Shear() - 90) * (M_PI / 180));' "$picture" \
	|| { echo "ServerPicture.cpp records the shear in another unit"; exit 1; }
grep -qF 'WriteSetFontRotation(font.Rotation());' "$picture" \
	|| { echo "ServerPicture.cpp records the rotation in another unit"; exit 1; }

out=$(mktemp -d /tmp/pdf-shapes-XXXXXX)
for file in DrawShape.cpp DrawShape.h SubPath.cpp SubPath.h Bezier.cpp \
		Bezier.h LinePathBuilder.cpp LinePathBuilder.h \
		PDFLinePathBuilder.cpp PDFLinePathBuilder.h PDFSystem.h; do
	cp "$source/$file" "$out/"
done
cp "$host"/* "$out/"

{
	echo '#include "PDFWriter.h"'
	echo '#include "DrawShape.h"'
	grep '^#define RAD2DEGREE' "$source/PDFWriter.h"
	for name in PushInternalState PopInternalState SetOrigin SetPenLocation \
			SetScale SetFontShear SetFontRotate StrokeOrClip FillOrClip \
			StrokeShape FillShape DrawShapeAtPen; do
		awk -v start="PDFWriter::$name(" '
			index($0, start) == 1 { print type; on = 1; found = 1 }
			on { print }
			on && /^}/ { exit }
			{ type = $0 }
			END { if (!found) exit 1 }' "$source/PDFWriter.cpp" \
			|| { echo "PDFWriter.cpp has no $name()" >&2; exit 1; }
	done
} > "$out/Extracted.cpp"

g++ -std=c++17 -fsanitize=address,undefined -fno-sanitize-recover=all \
	-fno-omit-frame-pointer -g -O1 -Wall -Wno-reorder -Wno-unused-variable \
	-Wno-format -Wno-write-strings -I "$out" "$out"/*.cpp \
	-o "$out/pdf_shapes_test"
status=0
"$out/pdf_shapes_test" || status=$?
rm -rf "$out"
exit "$status"
