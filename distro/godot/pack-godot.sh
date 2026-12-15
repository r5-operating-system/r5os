#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Pack the Godot editor and the R5 export templates as two hpkgs (step E4 of
# docs/design/GODOT-EDITOR.md, G10 of docs/design/GODOT.md), from the three
# binaries scripts/build-godot.sh left in $GODOT_SRC/out:
#
#   GODOT_TARGET=editor scripts/build-godot.sh
#   GODOT_TARGET=template_debug scripts/build-godot.sh
#   GODOT_TARGET=template_release scripts/build-godot.sh
#   distro/godot/pack-godot.sh
#
# godot-<version>-1-x86_64.hpkg            the editor, in apps/Godot, with
#     its Deskbar entry, its icon and the type of project.godot
# godot_templates-<version>-1-x86_64.hpkg  r5_debug.x86_64 and
#     r5_release.x86_64 in data/godot/export_templates/<version>.<status>,
#     where the R5 exporter looks first (platform/r5/export/export_plugin.cpp)
#
# Both carry Godot's LICENSE.txt and COPYRIGHT.txt. They are not in the
# image (owner, 15 Dec 2026): they are published with
# scripts/publish-package.sh <file> app.
#
# GODOT_SRC     R5's Godot build directory (default /home/nickr/r5os/godot-build)
# GODOT_R5_DIR  the godot-r5 checkout the binaries were built from, when it
#               is not the pinned commit in $GODOT_SRC/godot-r5
# HAIKU         the Haiku tree whose tools are used (default /home/nickr/r5os/haiku)
set -eu

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
GODOT_SRC="${GODOT_SRC:-/home/nickr/r5os/godot-build}"
HAIKU="${HAIKU:-/home/nickr/r5os/haiku}"
# shellcheck source=/dev/null
. "$ROOT/distro/godot/godot-r5.ref"

# The package revision: raise it when the same Godot version is packed
# again with a change.
REVISION=1

OUT="$GODOT_SRC/out"
STAGE="$GODOT_SRC/pkg"
PACKAGES="$ROOT/distro/packages/x86_64"

BIN="$HAIKU/generated.x86_64/cross-tools-x86_64/bin"
STRIP="$BIN/x86_64-unknown-haiku-strip"
TOOLDIR="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools"
PKG="$TOOLDIR/package/package"
RC="$TOOLDIR/rc/rc"
XRES="$TOOLDIR/xres"
MIMESET="$TOOLDIR/mimeset"
RESATTR="$TOOLDIR/resattr"
MIMEDB="$HAIKU/generated.x86_64/objects/common/data/mime_db/mime_db"
export LD_LIBRARY_PATH="$HAIKU/generated.x86_64/objects/linux/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in "$STRIP" "$PKG" "$RC" "$XRES" "$MIMESET" "$RESATTR"; do
	if [ ! -x "$tool" ]; then
		echo "missing $tool (build the Haiku tree's tools first)" >&2
		exit 1
	fi
done

if [ -n "${GODOT_R5_DIR:-}" ]; then
	SRC="$GODOT_R5_DIR"
	echo "godot-r5: $SRC (not the pinned commit)"
else
	SRC="$GODOT_SRC/godot-r5"
	if [ "$(git -C "$SRC" rev-parse HEAD 2>/dev/null || true)" != "$GODOT_R5_COMMIT" ]; then
		echo "$SRC is not at the pinned $GODOT_R5_COMMIT: run scripts/build-godot.sh first" >&2
		exit 1
	fi
fi

for file in godot.r5.editor.x86_64 godot.r5.template_debug.x86_64 godot.r5.template_release.x86_64 \
		LICENSE.txt COPYRIGHT.txt; do
	if [ ! -f "$OUT/$file" ]; then
		echo "missing $OUT/$file: build the editor and both templates first" >&2
		exit 1
	fi
done

# Godot's version, as version.py and core/version.h give it: "4.8" when the
# patch number is 0, and the status ("stable") for the templates' folder
# (GODOT_VERSION_FULL_CONFIG).
version_field() {
	sed -n "s/^$1 = \"\{0,1\}\([^\"]*\)\"\{0,1\}\$/\1/p" "$SRC/version.py" | head -1
}
major="$(version_field major)"
minor="$(version_field minor)"
patch="$(version_field patch)"
status="$(version_field status)"
if [ -z "$major" ] || [ -z "$minor" ] || [ -z "$patch" ] || [ -z "$status" ]; then
	echo "cannot read the version from $SRC/version.py" >&2
	exit 1
fi
number="$major.$minor"
if [ "$patch" != 0 ]; then
	number="$number.$patch"
fi
TEMPLATES_FOLDER="$number.$status"
# A Godot that is not stable is a pre-release of that version for Haiku's
# package kit ("4.9~beta1").
if [ "$status" = stable ]; then
	PKG_VERSION="$number"
else
	PKG_VERSION="$number~$status"
fi
echo "Godot $number ($status): packages $PKG_VERSION-$REVISION, templates in $TEMPLATES_FOLDER"

# The R5 libraries the editor and the templates link (libbe, libr5storage,
# libr5game, libr5power) are in the haiku package, as for the exported
# games (R5_DEFAULT_REQUIRES in platform/r5/export/export_plugin.cpp).
HAIKU_REQUIRES='haiku >= r1~beta6_r5_10103'

rm -rf "$STAGE"
mkdir -p "$STAGE/editor/apps/Godot" "$STAGE/editor/data/deskbar/menu/Applications" \
	"$STAGE/editor/data/mime_db/application" "$STAGE/editor/documentation/packages/godot" \
	"$STAGE/templates/data/godot/export_templates/$TEMPLATES_FOLDER" \
	"$STAGE/templates/documentation/packages/godot_templates" \
	"$STAGE/obj"

# The editor, with its resources: signature, version, the types it opens
# and the icon (distro/godot/Godot.rdef).
cp "$OUT/godot.r5.editor.x86_64" "$STAGE/editor/apps/Godot/Godot"
"$STRIP" "$STAGE/editor/apps/Godot/Godot"
sed 's/\r$//' "$ROOT/distro/godot/Godot.rdef" > "$STAGE/obj/Godot.rdef"
"$RC" -o "$STAGE/obj/Godot.rsrc" "$STAGE/obj/Godot.rdef"
"$XRES" -o "$STAGE/editor/apps/Godot/Godot" "$STAGE/obj/Godot.rsrc"
"$MIMESET" --mimedb "$MIMEDB" -f "$STAGE/editor/apps/Godot/Godot"
ln -s ../../../../apps/Godot/Godot "$STAGE/editor/data/deskbar/menu/Applications/Godot"

# The type of project.godot, as a file of Haiku's MIME database
# (distro/godot/x-godot-project.rdef); the registrar reads the data
# folders of all packages.
sed 's/\r$//' "$ROOT/distro/godot/x-godot-project.rdef" > "$STAGE/obj/x-godot-project.rdef"
"$RC" -o "$STAGE/obj/x-godot-project.rsrc" "$STAGE/obj/x-godot-project.rdef"
"$RESATTR" -O -o "$STAGE/editor/data/mime_db/application/x-godot-project" "$STAGE/obj/x-godot-project.rsrc"

# The templates, under the names the R5 exporter looks for.
cp "$OUT/godot.r5.template_debug.x86_64" \
	"$STAGE/templates/data/godot/export_templates/$TEMPLATES_FOLDER/r5_debug.x86_64"
cp "$OUT/godot.r5.template_release.x86_64" \
	"$STAGE/templates/data/godot/export_templates/$TEMPLATES_FOLDER/r5_release.x86_64"
"$STRIP" "$STAGE/templates/data/godot/export_templates/$TEMPLATES_FOLDER/r5_debug.x86_64" \
	"$STAGE/templates/data/godot/export_templates/$TEMPLATES_FOLDER/r5_release.x86_64"

for package in godot godot_templates; do
	stage=editor
	if [ "$package" = godot_templates ]; then
		stage=templates
	fi
	cp "$OUT/LICENSE.txt" "$OUT/COPYRIGHT.txt" "$STAGE/$stage/documentation/packages/$package/"
done

if strings "$STAGE/editor/apps/Godot/Godot" \
		"$STAGE/templates/data/godot/export_templates/$TEMPLATES_FOLDER/"* | grep -q '/home/nickr'; then
	echo "ERROR: a build path is in a Godot binary" >&2
	exit 1
fi

cat > "$STAGE/editor/.PackageInfo" <<EOF
name		godot
version		$PKG_VERSION-$REVISION
architecture	x86_64
summary		"Godot Engine, the 2D and 3D game engine"
description	"The Godot editor for R5 Operating System: make 2D and 3D games, run them from the editor and export them as R5 packages. The R5 export templates are in the package godot_templates. Built from $GODOT_R5_URL at $GODOT_R5_COMMIT."
packager	"R5 Operating System Contributors"
vendor		"R5 Operating System"
licenses {
	"MIT"
}
copyrights {
	"2014-present Godot Engine contributors"
	"2007-2014 Juan Linietsky, Ariel Manzur"
}
provides {
	godot = $PKG_VERSION
	app:Godot = $PKG_VERSION
}
requires {
	$HAIKU_REQUIRES
	lib:libGL
	lib:libvulkan
}
EOF

cat > "$STAGE/templates/.PackageInfo" <<EOF
name		godot_templates
version		$PKG_VERSION-$REVISION
architecture	x86_64
summary		"Godot Engine's export templates for R5 (debug and release)"
description	"The templates the Godot editor puts a game in when it exports it for R5 Operating System, a debug and a release one. Built from $GODOT_R5_URL at $GODOT_R5_COMMIT."
packager	"R5 Operating System Contributors"
vendor		"R5 Operating System"
licenses {
	"MIT"
}
copyrights {
	"2014-present Godot Engine contributors"
	"2007-2014 Juan Linietsky, Ariel Manzur"
}
provides {
	godot_templates = $PKG_VERSION
}
requires {
	godot == $PKG_VERSION
}
EOF

mkdir -p "$PACKAGES"
for package in godot godot_templates; do
	stage=editor
	if [ "$package" = godot_templates ]; then
		stage=templates
	fi
	file="$PACKAGES/$package-$PKG_VERSION-$REVISION-x86_64.hpkg"
	rm -f "$file"
	"$PKG" create -C "$STAGE/$stage" "$file"
	"$PKG" list "$file" | head -40
	echo "created $file"
done
