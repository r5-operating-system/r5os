#!/bin/bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step E4 (docs/design/GODOT-EDITOR.md), on the host: read the two packages
# distro/godot/pack-godot.sh made back with Haiku's own package tool.
#   check-e4-host.sh <folder with godot-*.hpkg and godot_templates-*.hpkg>
#   PACKAGE   Haiku's package tool (default: the one in ~/r5os/haiku)
# Prints "godot-e4: ok ..." or "godot-e4: FAIL ..." per check, and
# "godot-e4: host done ok" at the end when all passed.
set -u
DIR="$1"
HAIKU="${HAIKU:-$HOME/r5os/haiku}"
PACKAGE="${PACKAGE:-$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package/package}"
export LD_LIBRARY_PATH="${LD_LIBRARY_PATH:-$HAIKU/generated.x86_64/objects/linux/lib}"
failed=0
fail() { echo "godot-e4: FAIL $1"; failed=1; }
ok() { echo "godot-e4: ok $1"; }

EDITOR_PKG="$(ls "$DIR"/godot-[0-9]*-x86_64.hpkg 2>/dev/null | head -1)"
TEMPLATES_PKG="$(ls "$DIR"/godot_templates-[0-9]*-x86_64.hpkg 2>/dev/null | head -1)"
[ -n "$EDITOR_PKG" ] || { echo "godot-e4: FAIL no godot-*.hpkg in $DIR"; exit 1; }
[ -n "$TEMPLATES_PKG" ] || { echo "godot-e4: FAIL no godot_templates-*.hpkg in $DIR"; exit 1; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

# has <label> <file> <fixed string>...
has() {
	local label="$1" file="$2"
	shift 2
	for want in "$@"; do
		if grep -qF -- "$want" "$file"; then ok "$label $want"; else fail "$label $want"; fi
	done
}

for pkg in "$EDITOR_PKG" "$TEMPLATES_PKG"; do
	name="$(basename "$pkg")"
	if "$PACKAGE" list "$pkg" >"$WORK/$name.list" 2>&1; then
		ok "package list $name"
	else
		fail "package list $name: $(head -3 "$WORK/$name.list")"
	fi
	"$PACKAGE" list -i "$pkg" >"$WORK/$name.info" 2>&1 || fail "package list -i $name"
	"$PACKAGE" list -a "$pkg" >"$WORK/$name.attrs" 2>&1 || fail "package list -a $name"
done

E="$(basename "$EDITOR_PKG")"
T="$(basename "$TEMPLATES_PKG")"
has "editor info" "$WORK/$E.info" "name: godot" "architecture: x86_64" "license: MIT" \
	"provides: godot = " "provides: app:Godot = " \
	"requires: haiku>=r1~beta6_r5_10103" "requires: lib:libgl" "requires: lib:libvulkan"
has "editor file" "$WORK/$E.list" "Godot" "Applications" "x-godot-project" \
	"LICENSE.txt" "COPYRIGHT.txt" ".PackageInfo"
# The program's attributes (mimeset) and those of the MIME type file
# (resattr), as "<NAME size 'TYPE'>" lines in the tree.
has "editor attribute" "$WORK/$E.attrs" "<BEOS:APP_SIG" "<BEOS:TYPE" "<BEOS:APP_FLAGS" \
	"<BEOS:APP_VERSION" "<META:TYPE" "<META:PREF_APP" "<META:SNIFF_RULE" "<META:EXTENS" \
	"<META:S:DESC"
has "templates info" "$WORK/$T.info" "name: godot_templates" "provides: godot_templates = " \
	"requires: godot=="
has "templates file" "$WORK/$T.list" "export_templates" "r5_debug.x86_64" "r5_release.x86_64" \
	"LICENSE.txt" "COPYRIGHT.txt"

mkdir -p "$WORK/editor" "$WORK/templates"
(cd "$WORK/editor" && "$PACKAGE" extract "$EDITOR_PKG" >/dev/null 2>&1) || fail "package extract $E"
(cd "$WORK/templates" && "$PACKAGE" extract "$TEMPLATES_PKG" >/dev/null 2>&1) || fail "package extract $T"

link="$(readlink "$WORK/editor/data/deskbar/menu/Applications/Godot" 2>/dev/null)"
if [ "$link" = "../../../../apps/Godot/Godot" ]; then ok "deskbar link $link"; else fail "deskbar link '$link'"; fi
if [ -x "$WORK/editor/apps/Godot/Godot" ] && head -c 4 "$WORK/editor/apps/Godot/Godot" | grep -q ELF; then
	ok "editor program"
else
	fail "editor program"
fi
# The signature in the program's resources (xres) and in its attribute.
if grep -aq "application/x-vnd.godot" "$WORK/editor/apps/Godot/Godot"; then
	ok "editor signature resource"
else
	fail "editor signature resource"
fi
folder="$(ls -d "$WORK/templates/data/godot/export_templates/"*/ 2>/dev/null | head -1)"
case "$(basename "${folder:-none}")" in
	*.stable | *.beta* | *.rc* | *.dev* | *.alpha*) ok "templates folder $(basename "$folder")" ;;
	*) fail "templates folder '$folder'" ;;
esac
debug="$folder/r5_debug.x86_64"
release="$folder/r5_release.x86_64"
if [ -f "$debug" ] && [ -f "$release" ] && ! cmp -s "$debug" "$release"; then
	ok "templates debug $(stat -c %s "$debug") bytes, release $(stat -c %s "$release") bytes"
else
	fail "templates: both must be there and differ"
fi
# The exporter writes the .pck into the template's "pck" section
# (Embed PCK); stripping must keep it.
READELF="${READELF:-$HAIKU/generated.x86_64/cross-tools-x86_64/bin/x86_64-unknown-haiku-readelf}"
for template in "$debug" "$release"; do
	if "$READELF" -S -W "$template" 2>/dev/null | grep -q " pck "; then
		ok "pck section $(basename "$template")"
	else
		fail "pck section $(basename "$template")"
	fi
done
if [ "$failed" = 0 ]; then
	echo "godot-e4: host done ok"
else
	echo "godot-e4: host done FAIL"
fi
exit "$failed"
