#!/bin/bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step E4, engine part (docs/design/GODOT-EDITOR.md), on the host: read the
# templates package distro/godot/pack-godot.sh made back with Haiku's own
# package tool.
#   check-e4-host.sh <folder with godot_templates-*.hpkg>
#   PACKAGE   Haiku's package tool (default: the one in ~/r5os/haiku)
# Prints "godot-e4: ok ..." or "godot-e4: FAIL ..." per check, and
# "godot-e4: host done ok" at the end when all passed.
set -u
# Absolute: the extract below runs in a folder of its own.
DIR="$(cd "$1" && pwd)" || exit 1
HAIKU="${HAIKU:-$HOME/r5os/haiku}"
PACKAGE="${PACKAGE:-$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package/package}"
READELF="${READELF:-$HAIKU/generated.x86_64/cross-tools-x86_64/bin/x86_64-unknown-haiku-readelf}"
export LD_LIBRARY_PATH="$HAIKU/generated.x86_64/objects/linux/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
failed=0
fail() { echo "godot-e4: FAIL $1"; failed=1; }
ok() { echo "godot-e4: ok $1"; }

PKG="$(ls "$DIR"/godot_templates-[0-9]*-x86_64.hpkg 2>/dev/null | head -1)"
[ -n "$PKG" ] || { echo "godot-e4: FAIL no godot_templates-*.hpkg in $DIR"; exit 1; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

has() { # <label> <file> <fixed string>...
	local label="$1" file="$2"
	shift 2
	for want in "$@"; do
		if grep -qF -- "$want" "$file"; then ok "$label $want"; else fail "$label $want"; fi
	done
}

if "$PACKAGE" list "$PKG" >"$WORK/list" 2>&1; then
	ok "package list $(basename "$PKG")"
else
	fail "package list: $(head -3 "$WORK/list")"
fi
"$PACKAGE" list -i "$PKG" >"$WORK/info" 2>&1 || fail "package list -i"
has info "$WORK/info" "name: godot_templates" "architecture: x86_64" "license: MIT" \
	"provides: godot_templates = " "requires: haiku>=r1~beta6_r5_10103" \
	"requires: lib:libgl" "requires: lib:libvulkan"
has file "$WORK/list" "export_templates" "r5_debug.x86_64" "r5_release.x86_64" \
	"LICENSE.txt" "COPYRIGHT.txt" ".PackageInfo"

mkdir -p "$WORK/x"
(cd "$WORK/x" && "$PACKAGE" extract "$PKG" >/dev/null 2>&1) || fail "package extract"
folder="$(ls -d "$WORK/x/data/godot/export_templates/"*/ 2>/dev/null | head -1)"
case "$(basename "${folder:-none}")" in
	*.stable | *.beta* | *.rc* | *.dev* | *.alpha*) ok "folder $(basename "$folder")" ;;
	*) fail "folder '$folder'" ;;
esac
debug="${folder}r5_debug.x86_64"
release="${folder}r5_release.x86_64"
if [ -f "$debug" ] && [ -f "$release" ] && ! cmp -s "$debug" "$release"; then
	ok "templates debug $(stat -c %s "$debug") bytes, release $(stat -c %s "$release") bytes"
else
	fail "templates: both must be there and differ"
fi
for template in "$debug" "$release"; do
	name="$(basename "$template")"
	if [ -x "$template" ]; then ok "executable $name"; else fail "executable $name"; fi
	# The exporter writes the .pck into this section (Embed PCK).
	if "$READELF" -S -W "$template" 2>/dev/null | grep -q " pck "; then
		ok "pck section $name"
	else
		fail "pck section $name"
	fi
	if "$READELF" -S -W "$template" 2>/dev/null | grep -q " .symtab "; then
		fail "stripped $name"
	else
		ok "stripped $name"
	fi
done
if [ "$failed" = 0 ]; then
	echo "godot-e4: host done ok"
else
	echo "godot-e4: host done FAIL"
fi
exit "$failed"
