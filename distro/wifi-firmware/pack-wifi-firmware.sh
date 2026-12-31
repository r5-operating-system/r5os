#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Makes the package intel_wifi_firmwares: the files that Intel's Wi-Fi cards need
# to start, for the drivers iaxwifi200, idualwifi7260, iprowifi4965 and
# iprowifi3945. It takes the place of the HaikuPorts package with that name,
# so the package haiku finds what it asks for and an update replaces the old one.
#
#   distro/wifi-firmware/pack-wifi-firmware.sh
#
# Every file comes unchanged from linux-firmware, at the commit that firmware.tsv
# names for it. A file with another size or SHA-256 stops the script, and so does
# a card of iaxwifi200 without its file (check-names.py). The package lands
# in distro/packages/x86_64. Publishing it is another step, which needs the
# owner's yes (distro/packages/README.md).
#
# WORK   where linux-firmware goes (default ~/r5os/wifi-firmware)
# HAIKU  a built Haiku tree, for the package tool (default ~/r5os/haiku)
# OUT    where the package goes (default distro/packages/x86_64)
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
WORK="${WORK:-$HOME/r5os/wifi-firmware}"
HAIKU="${HAIKU:-$HOME/r5os/haiku}"
OUT="${OUT:-$ROOT/distro/packages/x86_64}"
DRIVER="$ROOT/distro/rest/src/add-ons/kernel/drivers/network/wlan/iaxwifi200/dev/pci"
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

# The history without the files; cat-file fetches each file it is asked for.
CLONE="$WORK/history"
if [ ! -d "$CLONE" ]; then
	git clone -q --bare --filter=blob:none "$FIRMWARE_URL" "$STAGE/history"
	mv "$STAGE/history" "$CLONE"
fi
if ! git -C "$CLONE" cat-file -e "$FIRMWARE_COMMIT^{commit}"; then
	git -C "$CLONE" fetch -q --filter=blob:none origin "$FIRMWARE_COMMIT"
fi

TREE="$STAGE/root"
DATA="$TREE/data/firmware"
mkdir -p "$DATA" "$TREE/data/licenses"
count=0
while IFS=$'\t' read -r file source commit size sha; do
	mkdir -p "$DATA/${file%/*}"
	git -C "$CLONE" cat-file blob "$commit:$source" > "$DATA/$file"
	if [ "$(stat -c %s "$DATA/$file")" != "$size" ] \
		|| [ "$(sha256sum < "$DATA/$file")" != "$sha  -" ]; then
		echo "$file is not the file of firmware.tsv" >&2
		exit 1
	fi
	chmod 644 "$DATA/$file"
	count=$((count + 1))
done < <(tr -d '\r' < "$HERE/firmware.tsv" | grep -v '^#')
echo "$count files, all as in firmware.tsv"
if ! cmp -s "$DATA/iaxwifi200/iwx-license" <(tr -d '\r' \
	< "$HERE/licenses/LICENCE.iwlwifi_firmware"); then
	echo "the licence is not the one that was read (licenses/)" >&2
	exit 1
fi
cp "$DATA/iaxwifi200/iwx-license" "$TREE/data/licenses/LICENCE.iwlwifi_firmware"
python3 -I "$HERE/check-names.py" "$DATA/iaxwifi200" \
	"$DRIVER/if_iwxvar.h" "$DRIVER/if_iwx.c"

name=intel_wifi_firmwares
version="$FIRMWARE_TAG-$FIRMWARE_REVISION"
result="$name-$version-x86_64.hpkg"
cat > "$TREE/.PackageInfo" <<END
name		$name
version		$version
architecture	x86_64
summary		"Firmware for Intel Wi-Fi cards"
description	"Files that Wi-Fi cards of Intel need to start. Intel makes them. They are unchanged, from linux-firmware."
packager	"R5 Operating System Contributors"
vendor		"R5OS"
licenses {
	"LICENCE.iwlwifi_firmware"
}
copyrights {
	"2006-2026 Intel Corporation"
}
provides {
	$name = $version
}
urls {
	"${FIRMWARE_URL%.git}"
}
END
# The day of the release, not of the packing. The package tool adds times of its
# own, so two packages with the same files still differ in a few bytes.
find "$TREE" -exec touch -h -d "$FIRMWARE_TAG 00:00:00 UTC" {} +
"$PACKAGE" create -q -C "$TREE" "$STAGE/$result"
mv -f "$STAGE/$result" "$OUT/"
(cd "$OUT" && stat -c '%n: %s bytes' "$result" && sha256sum "$result")
