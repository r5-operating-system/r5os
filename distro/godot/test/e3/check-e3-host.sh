#!/bin/bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step E3 on the build host (WSL): export the test project as an R5 package
# with a Linux editor and read it back with Haiku's own package tool, built
# for Linux in the Haiku tree:
#   check-e3-host.sh <linux-editor> <r5-template> <out-folder>
#   PACKAGE   Haiku's package tool (default: the one in ~/r5os/haiku)
# Writes <out-folder>/e3-host.hpkg (for run-e3.sh in the guest) and checks:
# the package reads without errors, its info and files, the program file
# is the template byte for byte, the .pck is beside it, and the root
# helper's package checks (e3-root-helper.sh --check-package) take it.
set -u
EDITOR="$1"
TEMPLATE="$2"
OUT="$3"
HERE="$(cd "$(dirname "$0")" && pwd)"
HAIKU="${HAIKU:-$HOME/r5os/haiku}"
PACKAGE="${PACKAGE:-$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package/package}"
export LD_LIBRARY_PATH="${LD_LIBRARY_PATH:-$HAIKU/generated.x86_64/objects/linux/lib}"
failed=0
fail() { echo "godot-e3: FAIL $1"; failed=1; }
ok() { echo "godot-e3: ok $1"; }

mkdir -p "$OUT"
PKG="$OUT/e3-host.hpkg"
bash "$HERE/export-e3.sh" "$EDITOR" "$TEMPLATE" "$PKG" || exit 1

if "$PACKAGE" list "$PKG" >"$PKG.list" 2>&1; then
	ok "package list"
else
	fail "package list: $(head -3 "$PKG.list")"
fi
"$PACKAGE" list -i "$PKG" >"$PKG.info" 2>&1 || fail "package list -i"
for want in "name: e3_game" "version: 1.2.3-1" "architecture: x86_64" \
	"summary: The R5 export test of the Godot editor." "vendor: R5 Operating System Contributors" \
	"copyright: 2026 R5 Operating System Contributors" "license: MIT" \
	"provides: e3_game = 1.2.3-1" "provides: app:e3_game = 1.2.3-1" \
	"requires: haiku>=r1~beta6_r5_10103" "requires: lib:libgl" "requires: lib:libvulkan"; do
	if grep -qF -- "$want" "$PKG.info"; then ok "info $want"; else fail "info $want"; fi
done
# The list is a tree, two spaces a level; the program's attributes are
# the "<NAME size 'TYPE'>" lines under it.
"$PACKAGE" list -a "$PKG" >"$PKG.attrs" 2>&1 || fail "package list -a"
for want in "<BEOS:TYPE  *35  'MIMS'>" "<BEOS:APP_SIG  *31  'MIMS'>" \
	"<BEOS:APP_FLAGS  *4  'APPF'>" "<BEOS:APP_VERSION  *340  'APPV'>"; do
	if grep -q -- "$want" "$PKG.attrs"; then ok "attribute $want"; else fail "attribute $want"; fi
done

# Unpack and compare.
X="$OUT/e3-host.extract"
rm -rf "$X"
mkdir -p "$X"
if (cd "$X" && "$PACKAGE" extract "$PKG" >/dev/null 2>&1); then
	ok "package extract"
else
	fail "package extract"
fi
for f in "apps/E3 Game/E3 Game" "apps/E3 Game/E3 Game.pck" .PackageInfo; do
	[ -f "$X/$f" ] && ok "file $f" || fail "file $f"
done
if cmp -s "$X/apps/E3 Game/E3 Game" "$TEMPLATE"; then ok "program is the template"; else fail "program differs from the template"; fi
link="$(readlink "$X/data/deskbar/menu/Applications/E3 Game")"
if [ "$link" = "../../../../apps/E3 Game/E3 Game" ]; then ok "deskbar link $link"; else fail "deskbar link '$link'"; fi
grep -q "^name" "$X/.PackageInfo" && ok ".PackageInfo" || fail ".PackageInfo"
if PACKAGE="$PACKAGE" bash "$HERE/e3-root-helper.sh" --check-package "$PKG" "$TEMPLATE"; then
	ok "root helper takes the package"
else
	fail "root helper refuses the package"
fi

# Packages the root helper must refuse: built from this one's files with
# one thing changed, by Haiku's own package tool.
refused() { # <label> <change command run in the extracted folder>
	local dir="$OUT/e3-bad" pkg="$OUT/e3-bad.hpkg"
	rm -rf "$dir" "$pkg"
	mkdir -p "$dir"
	(cd "$dir" && "$PACKAGE" extract "$PKG" >/dev/null 2>&1 && eval "$2") || { fail "refuse $1: could not build"; return; }
	(cd "$dir" && "$PACKAGE" create -q "$pkg" >/dev/null 2>&1) || { fail "refuse $1: package create"; return; }
	if PACKAGE="$PACKAGE" bash "$HERE/e3-root-helper.sh" --check-package "$pkg" "$TEMPLATE" >"$OUT/e3-bad.log" 2>&1; then
		fail "root helper takes $1"
	else
		ok "root helper refuses $1 ($(grep -o 'refuses: .*' "$OUT/e3-bad.log" | head -1))"
	fi
	rm -rf "$dir" "$pkg"
}
refused "a setuid program" 'chmod 4755 "apps/E3 Game/E3 Game"'
refused "a setgid program" 'chmod 2755 "apps/E3 Game/E3 Game"'
refused "another program" 'printf x >>"apps/E3 Game/E3 Game"'
refused "a changed program" 'printf "\\177" | dd of="apps/E3 Game/E3 Game" bs=1 seek=4096 conv=notrunc 2>/dev/null'
refused "a second file" 'cp "apps/E3 Game/E3 Game.pck" "apps/E3 Game/tool"'

# With the .pck in the program: no .pck beside it, and the program is the
# template with the pack appended.
EPKG="$OUT/e3-host-embed.hpkg"
if bash "$HERE/export-e3.sh" "$EDITOR" "$TEMPLATE" "$EPKG" embed; then
	"$PACKAGE" list "$EPKG" >"$EPKG.list" 2>&1 && ok "embed package list" || fail "embed package list"
	EX="$OUT/e3-host-embed.extract"
	rm -rf "$EX"
	mkdir -p "$EX"
	(cd "$EX" && "$PACKAGE" extract "$EPKG" >/dev/null 2>&1) || fail "embed package extract"
	[ ! -e "$EX/apps/E3 Game/E3 Game.pck" ] && ok "embed no .pck beside" || fail "embed .pck beside"
	size="$(stat -c %s "$EX/apps/E3 Game/E3 Game" 2>/dev/null || echo 0)"
	[ "$size" -gt "$(stat -c %s "$TEMPLATE")" ] && ok "embed program $size bytes" || fail "embed program $size bytes"
	if PACKAGE="$PACKAGE" bash "$HERE/e3-root-helper.sh" --check-package "$EPKG" "$TEMPLATE"; then
		ok "root helper takes the embed package"
	else
		fail "root helper refuses the embed package"
	fi
	rm -rf "$EX"
else
	fail "embed export"
fi
rm -rf "$X"

echo "godot-e3: host package $PKG"
[ "$failed" = 0 ] && echo "godot-e3: host done ok" || echo "godot-e3: host done failed"
exit "$failed"
