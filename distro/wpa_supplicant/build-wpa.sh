#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
#
# Cross build of wpa_supplicant for x86_64 Haiku with SAE, PMF and OWE.
# The source is fetched by pins.sh. The result is an hpkg the image pin
# selects instead of the HaikuPorts package. arm64 and riscv64 are not built.
set -e
HERE=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
. "$HERE/pins.sh"
HAIKU=${HAIKU:-$HOME/r5os/haiku}
CROSS=$HAIKU/generated.x86_64/cross-tools-x86_64
CC="$CROSS/bin/x86_64-unknown-haiku-gcc"
CXX="$CROSS/bin/x86_64-unknown-haiku-g++"
WORK=${WPA_WORK:-$HOME/r5-wpa-build}
SRC=$WORK/src
PKG=$HERE/../../distro/packages/x86_64
# HERE is distro/wpa_supplicant, so the packages dir is two levels up
# only when this file lives in the repository. Prefer the checkout next
# to this script's repository root.
ROOT=$(CDPATH= cd -- "$HERE/../.." && pwd)
PKG=$ROOT/distro/packages/x86_64
OPENSSL=$HAIKU/generated.x86_64/build_packages/openssl3-3.5.7-1-x86_64
OBJ=$HAIKU/generated.x86_64/objects/haiku/x86_64/release

"$CC" --version | head -1 | grep -q ' 13\.3\.0$'

rm -rf "$SRC"
mkdir -p "$WORK" "$PKG"
if [ ! -f "$WORK/wpa.tar.gz" ]; then
	curl -fsSL -o "$WORK/wpa.tar.gz" "$WPA_URL"
fi
echo "$WPA_SHA256  $WORK/wpa.tar.gz" | sha256sum -c -
mkdir -p "$SRC"
tar -xzf "$WORK/wpa.tar.gz" -C "$SRC" --strip-components=1
python3 "$HERE/patch-src.py" "$SRC"

INCLUDES="-I$ROOT/distro/kernel/src/libs/compat/freebsd_wlan -I$HAIKU/src/libs/compat/freebsd_wlan -I$HAIKU/src/libs/compat/freebsd_network -I$HAIKU/src/libs/compat/freebsd_network/compat -I$HAIKU/headers -I$HAIKU/headers/os -I$HAIKU/headers/private -I$HAIKU/headers/private/net -I$HAIKU/headers/private/shared -I$HAIKU/headers/posix -I$OPENSSL/develop/headers -I$ROOT/distro/network/netapi"
LIBS_EXTRA="-L$OPENSSL/develop/lib -L$OBJ/kits -L$OBJ/kits/network/libnetapi/ssl -L$OBJ/system/libnetwork -L$CROSS/sysroot/boot/system/develop/lib -lstdc++"
printf 'CFLAGS += %s\nLIBS += %s\n' "-ffile-prefix-map=$HOME/= $INCLUDES" "$LIBS_EXTRA" >> "$SRC/wpa_supplicant/.config"

TOOLS=$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools
export PATH="$TOOLS/rc:$TOOLS/resattr:$TOOLS:$PATH"

cd "$SRC/wpa_supplicant"
make CC="$CC" LDO="$CXX" BINDIR=/bin -j"$(nproc)" wpa_supplicant || test -x wpa_supplicant
test -x wpa_supplicant
# GCC's own library brings debug information with the folder it was built in.
"$CROSS/bin/x86_64-unknown-haiku-strip" --strip-debug wpa_supplicant
# Embed Haiku resources (BEOS:APP_SIG, B_EXCLUSIVE_LAUNCH | B_BACKGROUND_APP,
# icon) so be_roster->Launch(kWPASupplicantSignature) can find and launch it.
"$TOOLS/rc/rc" -I "$HAIKU/headers/os" -I "$HAIKU/headers/os/app" \
	-I "$HAIKU/headers/os/interface" -I "$HAIKU/headers/os/storage" \
	-o wpa_supplicant.rsrc wpa_gui-haiku/wpa_supplicant.rdef
"$TOOLS/xres" -o wpa_supplicant wpa_supplicant.rsrc
echo "built $(pwd)/wpa_supplicant"

STAGE=$WORK/stage
rm -rf "$STAGE"
mkdir -p "$STAGE/bin"
cp wpa_supplicant "$STAGE/bin/wpa_supplicant"
chmod 755 "$STAGE/bin/wpa_supplicant"
"$TOOLS/resattr/resattr" -o "$STAGE/bin/wpa_supplicant" wpa_supplicant.rsrc
cat > "$STAGE/.PackageInfo" <<EOF
name			wpa_supplicant
version			$WPA_VERSION
architecture		x86_64
summary			"WPA supplicant with SAE, PMF and OWE"
description		"R5 build of wpa_supplicant 2.11. SAE, protected management frames and OWE are on."
vendor			"R5OS"
packager		"R5OS Contributors <https://github.com/r5-operating-system/r5os>"
licenses		"BSD (3-clause)"
copyrights {
	"2002-2022 Jouni Malinen and contributors"
	"2011 Michael Lotz"
	"2010 Axel Dörfler"
}
provides {
	wpa_supplicant = 2.11.r5.10
	cmd:wpa_supplicant = 2.11.r5.10
}
requires {
	haiku
	lib:libcrypto
}
EOF
PACKAGE_TOOL=$TOOLS/package/package
"$PACKAGE_TOOL" create -C "$STAGE" "$PKG/wpa_supplicant-$WPA_VERSION-x86_64.hpkg"
echo "hpkg $PKG/wpa_supplicant-$WPA_VERSION-x86_64.hpkg"
