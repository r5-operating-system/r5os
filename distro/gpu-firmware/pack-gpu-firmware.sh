#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Makes the two packages with the firmware of graphics cards:
# r5_amd_gpu_firmware (amdgpu and radeon) and r5_intel_gpu_firmware (i915 and
# xe). The files go to data/firmware, where request_firmware() of the Linux layer
# looks (distro/graphics/linux-layer/src/r5_firmware.c), unchanged, with their
# licences in data/licenses.
#
#   distro/gpu-firmware/pack-gpu-firmware.sh [--new-list]
#
# It fetches only the folders it needs of linux-firmware, at the commit in
# pins.sh, and stops when a file is not the one of firmware.tsv. --new-list
# writes that list instead, for a new version. The packages land in
# distro/packages/x86_64. Publishing them is another step, which needs the
# owner's yes (distro/packages/README.md).
#
# WORK   where linux-firmware goes (default ~/r5os/gpu-firmware)
# HAIKU  a built Haiku tree, for the package tool (default ~/r5os/haiku)
# OUT    where the packages go (default distro/packages/x86_64)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
WORK="${WORK:-$HOME/r5os/gpu-firmware}"
HAIKU="${HAIKU:-$HOME/r5os/haiku}"
OUT="${OUT:-$ROOT/distro/packages/x86_64}"
# shellcheck source=/dev/null
. "$HERE/pins.sh"
TOOLS="$HAIKU/generated.x86_64/objects/linux"
PACKAGE="$TOOLS/x86_64/release/tools/package/package"
export LD_LIBRARY_PATH="$TOOLS/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
if [ ! -x "$PACKAGE" ]; then
	echo "missing $PACKAGE (build the Haiku tree once)" >&2
	exit 1
fi

mkdir -p "$WORK" "$OUT"
STAGE="$(mktemp -d "$WORK/stage.XXXXXX")"
trap 'rm -rf "${STAGE:?}"' EXIT

CLONE="$WORK/linux-firmware-$FIRMWARE_TAG"
if [ ! -d "$CLONE" ]; then
	git clone -q --depth 1 --filter=blob:none --sparse --branch "$FIRMWARE_TAG" \
		-c core.autocrlf=false -c advice.detachedHead=false "$FIRMWARE_URL" "$STAGE/clone"
	git -C "$STAGE/clone" sparse-checkout set amdgpu radeon i915 xe LICENSES
	mv "$STAGE/clone" "$CLONE"
fi
if [ "$(git -C "$CLONE" rev-parse HEAD)" != "$FIRMWARE_COMMIT" ]; then
	echo "$CLONE is not at $FIRMWARE_COMMIT" >&2
	exit 1
fi

if [ "${1:-}" = "--new-list" ]; then
	python3 -I "$HERE/make-list.py" "$CLONE"
else
	python3 -I "$HERE/make-list.py" "$CLONE" --check
fi

pack() { # <amd|intel> <maker> <drivers>
	local name="r5_$1_gpu_firmware" root="$STAGE/$1" licence
	local version="$FIRMWARE_TAG-$FIRMWARE_REVISION"
	local result="$STAGE/$name-$version-x86_64.hpkg"
	mkdir -p "$root/data/firmware" "$root/data/licenses"
	while IFS=$'\t' read -r file package licence size target; do
		[ "$package" = "$1" ] || continue
		mkdir -p "$root/data/firmware/${file%/*}"
		if [ "$size" = link ]; then
			ln -s "$target" "$root/data/firmware/$file"
		else
			install -m 644 "$CLONE/$file" "$root/data/firmware/$file"
		fi
		# Every haiku system has a licence "MIT"; this one carries AMD's notice.
		if [ "$licence" = MIT ]; then
			[ -f "$root/data/licenses/MIT (radeon microcode)" ] && continue
			{
				echo "Copyright 2007-2009 Advanced Micro Devices, Inc."
				echo
				cat "$CLONE/LICENSES/MIT"
			} > "$root/data/licenses/MIT (radeon microcode)"
		elif [ ! -f "$root/data/licenses/$licence" ]; then
			install -m 644 "$CLONE/LICENSES/$licence" "$root/data/licenses/$licence"
		fi
	done < <(grep -v '^#' "$HERE/firmware.tsv")
	{
		cat <<EOF
name		$name
version		$version
architecture	x86_64
summary		"Firmware for $2 graphics cards"
description	"Files that graphics cards of $2 need to start, to save power or to play videos, for $3. $2 makes them. They are unchanged, from linux-firmware $FIRMWARE_TAG."
packager	"R5 Operating System Contributors"
vendor		"R5 Operating System"
licenses {
EOF
		(cd "$root/data/licenses" && printf '\t"%s"\n' *)
		cat <<EOF
}
copyrights {
	"$2"
}
provides {
	$name = $version
}
urls {
	"${FIRMWARE_URL%.git}"
}
EOF
	} > "$root/.PackageInfo"
	# The day of the release, not of the packing. The package tool adds times of
	# its own, so two packages with the same files still differ in a few bytes.
	find "$root" -exec touch -h -d "$FIRMWARE_TAG 00:00:00 UTC" {} +
	"$PACKAGE" create -q -C "$root" "$result"
	mv -f "$result" "$OUT/"
	echo "$name: packed $(stat -c %s "$OUT/${result##*/}") bytes"
}
pack amd AMD "the drivers amdgpu and radeon"
pack intel Intel "the drivers i915 and xe"
(cd "$OUT" && sha256sum r5_*_gpu_firmware-"$FIRMWARE_TAG-$FIRMWARE_REVISION"-x86_64.hpkg)
