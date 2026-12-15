#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The R5-built packages a compile needs, for the compile check
# (docs/design/CI-COMPILE.md). The same packages and hashes as
# scripts/pin-mesa-packages.sh, through scripts/r5-packages.sh, without
# the image's repository files (no image is built):
#
# - the image packages go into haiku/generated.x86_64/download, where jam
#   finds the R5 builds of Mesa, SDL, libarchive and the rest that
#   pin-haikuports-list.sh names in the HaikuPorts list, instead of
#   downloading them from HaikuPorts (which does not have them);
# - skia_devel and pdfium_devel are unpacked to the staging trees that
#   app_server and the PDF translator link (~/r5os/skia-build,
#   ~/r5os/pdfium-build), with the package tool jam built.
#
#   fetch-packages.sh <repo root>
set -euo pipefail
ROOT="$(cd "${1:?repo root}" && pwd)"
HAIKU="$ROOT/haiku"
DL="$HAIKU/generated.x86_64/download"
PKG_TOOL="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package/package"
# shellcheck source=/dev/null
. "$ROOT/scripts/r5-packages.sh"
mkdir -p "$DL"

# The HaikuPorts security updates pin-mesa-packages.sh fetches from
# HaikuPorts "current" by hash (the pinned list names those versions, which
# the build-packages repository does not have). Its fetch lines are read
# from that script, so the list stays in one place. HaikuPorts drops an
# old update when a newer one comes (openssl3 3.5.9-1 was gone on 15 Dec
# 2026); the image's openssl build feature needs it, a compile without an
# image profile does not, so a missing one is a warning here.
fetch_haikuports_pkg() {
	local name="$1" sha="$2"
	if echo "$sha  $DL/$name" | sha256sum -c --status 2>/dev/null; then
		return 0
	fi
	if ! curl -fsSL --retry 3 -o "$DL/$name.tmp" \
			"https://eu.hpkg.haiku-os.org/haikuports/master/x86_64/current/packages/$name"; then
		rm -f "$DL/$name.tmp"
		echo "::warning title=compile check::$name is no longer on HaikuPorts" \
			"(pinned in scripts/pin-mesa-packages.sh); not fetched"
		return 0
	fi
	mv -f "$DL/$name.tmp" "$DL/$name"
	echo "$sha  $DL/$name" | sha256sum -c --status
}
while read -r _ name sha; do
	fetch_haikuports_pkg "$name" "$sha"
done < <(grep -E '^fetch_haikuports_pkg [^ ]+\.hpkg [0-9a-f]{64}$' \
	"$ROOT/scripts/pin-mesa-packages.sh")

for name in $(r5_pkg_list image); do
	src="$(r5_pkg_fetch "$name")"
	cmp -s "$src" "$DL/$name" || cp -f "$src" "$DL/$name"
done

stage() {
	local role="$1" dir="$2" probe="$3" name src
	for name in $(r5_pkg_list "$role"); do
		src="$(r5_pkg_fetch "$name")"
		if [[ ! -f "$dir/develop/lib/$probe" ]]; then
			mkdir -p "$dir"
			"$PKG_TOOL" extract -C "$dir" "$src"
			echo "$role staging tree unpacked from $name"
		fi
	done
}
stage skia "$HOME/r5os/skia-build/pkg-root" libskia.a
stage pdfium "$HOME/r5os/pdfium-build/pkg-root" libpdfium.a
