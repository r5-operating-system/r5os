#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Pack Godot's R5 export templates, debug and release, as one hpkg (the
# engine part of step E4 of docs/design/GODOT-EDITOR.md, G10 of
# docs/design/GODOT.md), from what scripts/build-godot.sh left in
# $GODOT_SRC/out/package:
#
#   GODOT_PACKAGE=yes GODOT_TARGET=template_debug scripts/build-godot.sh
#   GODOT_PACKAGE=yes GODOT_TARGET=template_release scripts/build-godot.sh
#   distro/godot/pack-godot.sh
#
# GODOT_PACKAGE=yes builds them with Godot's default
# disable_path_overrides=yes, into $GODOT_SRC/out/package: a game made
# with them runs only its own pack, not --path, --main-pack or --script.
#
# godot_templates-<version>-1-x86_64.hpkg holds r5_debug.x86_64 and
# r5_release.x86_64 in data/godot/export_templates/<version>.<status>, the
# folder and names the R5 exporter looks for (platform/r5/export of
# godot-r5, step E3), and Godot's LICENSE.txt and COPYRIGHT.txt. The
# editor's package comes with the editor (owner, 15 Dec 2026). Not in the
# image: published with scripts/publish-package.sh <file> app.
#
# GODOT_SRC     R5's Godot build directory (default /home/nickr/r5os/godot-build)
# GODOT_R5_DIR  the godot-r5 checkout the templates were built from, when it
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
BUILT="$OUT/package"
STAGE="$GODOT_SRC/pkg"
PACKAGES="$ROOT/distro/packages/x86_64"

STRIP="$HAIKU/generated.x86_64/cross-tools-x86_64/bin/x86_64-unknown-haiku-strip"
PKG="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package/package"
export LD_LIBRARY_PATH="$HAIKU/generated.x86_64/objects/linux/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in "$STRIP" "$PKG"; do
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
# Both templates built from this checkout, clean: build-godot.sh writes the
# commit next to each binary.
for target in template_debug template_release; do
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
echo "Godot $number ($status): package $PKG_VERSION-$REVISION, templates in $FOLDER"

# What a game made with the templates needs, as the R5 exporter writes it
# for exported games (step E3): OpenGL (libGL.so.1 is linked), the Vulkan
# loader (loaded at run time), and the R5 libraries that live in the haiku
# package
# (libr5storage, libr5game, and with #5542 libr5power, a hard NEEDED). The
# haiku package provides no "lib:" names, so the requirement is a haiku
# version: the build of the Power Kit's BPowerHold (#5537). That build
# number (10103) was not raised with it, so an R5 built from 10103 before
# #5537 also passes; raise this with the next build number.
HAIKU_REQUIRES='haiku >= r1~beta6_r5_10103'

rm -rf "$STAGE"
TEMPLATES="$STAGE/data/godot/export_templates/$FOLDER"
mkdir -p "$TEMPLATES" "$STAGE/documentation/packages/godot_templates"
cp "$BUILT/godot.r5.template_debug.x86_64" "$TEMPLATES/r5_debug.x86_64"
cp "$BUILT/godot.r5.template_release.x86_64" "$TEMPLATES/r5_release.x86_64"
# The exporter writes the .pck into the "pck" section (Embed PCK); strip
# keeps allocated sections and the section table.
"$STRIP" "$TEMPLATES/r5_debug.x86_64" "$TEMPLATES/r5_release.x86_64"
cp "$OUT/LICENSE.txt" "$OUT/COPYRIGHT.txt" "$STAGE/documentation/packages/godot_templates/"

# No path of the build machine in a template.
for leak in "$GODOT_SRC" "$HOME"; do
	if strings "$TEMPLATES/r5_debug.x86_64" "$TEMPLATES/r5_release.x86_64" | grep -qF -- "$leak"; then
		echo "ERROR: $leak is in a template" >&2
		exit 1
	fi
done

cat > "$STAGE/.PackageInfo" <<EOF
name		godot_templates
version		$PKG_VERSION-$REVISION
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
file="$PACKAGES/godot_templates-$PKG_VERSION-$REVISION-x86_64.hpkg"
rm -f "$file"
"$PKG" create -C "$STAGE" "$file"
"$PKG" list "$file"
echo "created $file"
