#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Pack Godot for R5 as two hpkgs (step E4 of docs/design/GODOT-EDITOR.md,
# G10 of docs/design/GODOT.md), from what scripts/build-godot.sh left in
# $GODOT_SRC/out/package:
#
#   GODOT_PACKAGE=yes GODOT_TARGET=editor scripts/build-godot.sh
#   GODOT_PACKAGE=yes GODOT_TARGET=template_debug scripts/build-godot.sh
#   GODOT_PACKAGE=yes GODOT_TARGET=template_release scripts/build-godot.sh
#   distro/godot/pack-godot.sh
#
# GODOT_PACKAGE=yes builds release builds (production=yes: no debug
# symbols; no link-time optimization, like everything R5 builds), and the
# templates with Godot's default disable_path_overrides=yes: a game made
# with them runs only its own pack, not --path, --main-pack or --script.
#
# godot-<version>-<revision>-x86_64.hpkg: the editor as apps/Godot/Godot
# with its resources (distro/godot/Godot.rdef: signature, version, the type
# it opens, the icon), a Deskbar entry in Applications, and the type of
# project.godot (distro/godot/x-godot-project.rdef) in data/mime_db, so
# Tracker opens a project in the editor.
#
# godot_templates-<version>-<revision>-x86_64.hpkg: r5_debug.x86_64 and
# r5_release.x86_64 in data/godot/export_templates/<version>.<status>, the
# folder and names the R5 exporter looks for (platform/r5/export of
# godot-r5, step E3). The editor requires it, so an R5 export works once
# Godot is installed.
#
# Both carry Godot's LICENSE.txt and COPYRIGHT.txt. Not in the image (owner,
# 15 Dec 2026): published with scripts/publish-package.sh <file> app.
#
# GODOT_SRC     R5's Godot build directory (default ~/r5os/godot-build)
# GODOT_R5_DIR  the godot-r5 checkout the binaries were built from, when it
#               is not the pinned commit in $GODOT_SRC/godot-r5
# HAIKU         the Haiku tree whose tools are used (default ~/r5os/haiku)
set -eu

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
GODOT_SRC="${GODOT_SRC:-$HOME/r5os/godot-build}"
HAIKU="${HAIKU:-$HOME/r5os/haiku}"
# shellcheck source=/dev/null
. "$ROOT/distro/godot/godot-r5.ref"

# The package revisions: raise one when the same Godot version is packed
# again with a change. godot_templates 4.8-1 was the templates of
# r5-4.8-keep-on 2dacb22 (#5591); 4.8-2 is the release build at this pin; godot
# 4.8-3 is that build with the icon of project.godot.
EDITOR_REVISION=3
TEMPLATES_REVISION=2

OUT="$GODOT_SRC/out"
BUILT="$OUT/package"
STAGE="$GODOT_SRC/pkg"
PACKAGES="$ROOT/distro/packages/x86_64"

STRIP="$HAIKU/generated.x86_64/cross-tools-x86_64/bin/x86_64-unknown-haiku-strip"
TOOLDIR="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools"
PKG="$TOOLDIR/package/package"
RC="$TOOLDIR/rc/rc"
XRES="$TOOLDIR/xres"
MIMESET="$TOOLDIR/mimeset"
RESATTR="$TOOLDIR/resattr/resattr"
MIMEDB="$HAIKU/generated.x86_64/objects/common/data/mime_db/mime_db"
export LD_LIBRARY_PATH="$HAIKU/generated.x86_64/objects/linux/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in "$STRIP" "$PKG" "$RC" "$XRES" "$MIMESET" "$RESATTR"; do
	if [ ! -f "$tool" ] || [ ! -x "$tool" ]; then
		echo "missing $tool (build the Haiku tree's tools first)" >&2
		exit 1
	fi
done
if [ ! -d "$MIMEDB" ]; then
	echo "missing $MIMEDB (build the Haiku tree first)" >&2
	exit 1
fi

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
HEAD="$(git -C "$SRC" rev-parse HEAD 2>/dev/null || true)"
if [ -z "$HEAD" ]; then
	echo "$SRC is not a git checkout" >&2
	exit 1
fi
if [ -n "$(git -C "$SRC" status --porcelain --untracked-files=no)" ]; then
	echo "$SRC has changed files: pack only a clean checkout" >&2
	git -C "$SRC" status --short --untracked-files=no | head -10 >&2
	exit 1
fi

for file in LICENSE.txt COPYRIGHT.txt; do
	if [ ! -f "$OUT/$file" ]; then
		echo "missing $OUT/$file: run scripts/build-godot.sh first" >&2
		exit 1
	fi
done
# All three built from this checkout, clean: build-godot.sh writes the
# commit next to each binary.
for target in editor template_debug template_release; do
	file="$BUILT/godot.r5.$target.x86_64"
	if [ ! -f "$file" ]; then
		echo "missing $file: GODOT_PACKAGE=yes GODOT_TARGET=$target scripts/build-godot.sh" >&2
		exit 1
	fi
	stamp="$(cat "$file.commit" 2>/dev/null || true)"
	if [ "$stamp" != "$HEAD" ]; then
		echo "$file was built from '${stamp:-unknown}', not from $HEAD: build it again" >&2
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
FOLDER="$number.$status"
# A Godot that is not stable is a pre-release of that version for Haiku's
# package kit ("4.9~beta1").
if [ "$status" = stable ]; then
	PKG_VERSION="$number"
else
	PKG_VERSION="$number~$status"
fi
# The editor's app_version resource must name the same version.
if ! grep -q "major  = $major," "$ROOT/distro/godot/Godot.rdef" \
		|| ! grep -q "middle = $minor," "$ROOT/distro/godot/Godot.rdef" \
		|| ! grep -q "minor  = $patch," "$ROOT/distro/godot/Godot.rdef"; then
	echo "distro/godot/Godot.rdef: app_version is not $major.$minor.$patch" >&2
	exit 1
fi
echo "Godot $number ($status): godot $PKG_VERSION-$EDITOR_REVISION," \
	"godot_templates $PKG_VERSION-$TEMPLATES_REVISION, templates in $FOLDER"

# What the editor and a game made with the templates need, as the R5
# exporter writes it for exported games (step E3): OpenGL (libGL.so.1 is
# linked), the Vulkan loader (loaded at run time), and the R5 libraries
# that live in the haiku package (libr5storage, libr5game, and with #5542
# libr5power, a hard NEEDED). The haiku package provides no "lib:" names,
# so the requirement is a haiku version: the build of the Power Kit's
# BPowerHold (#5537). That build number (10103) was not raised with it, so
# an R5 built from 10103 before #5537 also passes; raise this with the next
# build number.
HAIKU_REQUIRES='haiku >= r1~beta6_r5_10103'

rm -rf "$STAGE"
EDITOR="$STAGE/editor"
TEMPLATES_ROOT="$STAGE/templates"
TEMPLATES="$TEMPLATES_ROOT/data/godot/export_templates/$FOLDER"
mkdir -p "$EDITOR/apps/Godot" "$EDITOR/data/deskbar/menu/Applications" \
	"$EDITOR/data/mime_db/application" "$EDITOR/documentation/packages/godot" \
	"$TEMPLATES" "$TEMPLATES_ROOT/documentation/packages/godot_templates" "$STAGE/obj"

# The editor, with its resources (distro/godot/Godot.rdef); mimeset turns
# them into the attributes Tracker and the roster read, as jam's MimeSet
# and scripts/build-vkcube.sh do.
cp "$BUILT/godot.r5.editor.x86_64" "$EDITOR/apps/Godot/Godot"
"$STRIP" "$EDITOR/apps/Godot/Godot"
sed 's/\r$//' "$ROOT/distro/godot/Godot.rdef" >"$STAGE/obj/Godot.rdef"
"$RC" -o "$STAGE/obj/Godot.rsrc" "$STAGE/obj/Godot.rdef"
"$XRES" -o "$EDITOR/apps/Godot/Godot" "$STAGE/obj/Godot.rsrc"
"$MIMESET" -f --mimedb "$MIMEDB" "$EDITOR/apps/Godot/Godot"
ln -s ../../../../apps/Godot/Godot "$EDITOR/data/deskbar/menu/Applications/Godot"

# The type of project.godot, as a file of Haiku's MIME database: the
# registrar reads the data/mime_db folders of the installed packages.
sed 's/\r$//' "$ROOT/distro/godot/x-godot-project.rdef" >"$STAGE/obj/x-godot-project.rdef"
"$RC" -o "$STAGE/obj/x-godot-project.rsrc" "$STAGE/obj/x-godot-project.rdef"
: >"$EDITOR/data/mime_db/application/x-godot-project"
"$RESATTR" -O -o "$EDITOR/data/mime_db/application/x-godot-project" "$STAGE/obj/x-godot-project.rsrc"

# The templates, under the names the R5 exporter looks for. The exporter
# writes the .pck into the "pck" section (Embed PCK); strip keeps allocated
# sections and the section table.
cp "$BUILT/godot.r5.template_debug.x86_64" "$TEMPLATES/r5_debug.x86_64"
cp "$BUILT/godot.r5.template_release.x86_64" "$TEMPLATES/r5_release.x86_64"
"$STRIP" "$TEMPLATES/r5_debug.x86_64" "$TEMPLATES/r5_release.x86_64"

cp "$OUT/LICENSE.txt" "$OUT/COPYRIGHT.txt" "$EDITOR/documentation/packages/godot/"
cp "$OUT/LICENSE.txt" "$OUT/COPYRIGHT.txt" "$TEMPLATES_ROOT/documentation/packages/godot_templates/"

# No path of the build machine in a binary.
for leak in "$GODOT_SRC" "$HOME"; do
	if strings "$EDITOR/apps/Godot/Godot" "$TEMPLATES/r5_debug.x86_64" \
			"$TEMPLATES/r5_release.x86_64" | grep -qF -- "$leak"; then
		echo "ERROR: $leak is in a Godot binary" >&2
		exit 1
	fi
done

cat >"$EDITOR/.PackageInfo" <<EOF
name		godot
version		$PKG_VERSION-$EDITOR_REVISION
architecture	x86_64
summary		"Godot Engine, the 2D and 3D game engine"
description	"The Godot editor for R5 Operating System: make 2D and 3D games, run them from the editor and export them as R5 packages. Built from $GODOT_R5_URL at $HEAD."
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
	godot_templates == $PKG_VERSION
}
EOF

cat >"$TEMPLATES_ROOT/.PackageInfo" <<EOF
name		godot_templates
version		$PKG_VERSION-$TEMPLATES_REVISION
architecture	x86_64
summary		"Godot Engine's export templates for R5 (debug and release)"
description	"The programs the Godot editor puts a game in when it exports it for R5 Operating System, a debug and a release one. Built from $GODOT_R5_URL at $HEAD."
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
	$HAIKU_REQUIRES
	lib:libGL
	lib:libvulkan
}
EOF

mkdir -p "$PACKAGES"
pack() { # <name> <revision> <stage>
	local file="$PACKAGES/$1-$PKG_VERSION-$2-x86_64.hpkg"
	rm -f "$file"
	"$PKG" create -C "$3" "$file"
	"$PKG" list "$file" | head -40
	echo "created $file"
}
pack godot "$EDITOR_REVISION" "$EDITOR"
pack godot_templates "$TEMPLATES_REVISION" "$TEMPLATES_ROOT"
