#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
#
# Cross-build vkQuake2 1.5.10 from the pinned r5-operating-system/vkQuake2
# fork commit, link R5's First-Start window (libr5ui/libr5icons) and icon
# resources, and pack vkquake2-1.5.10-4-x86_64.hpkg. Its Deskbar link is in
# Games since revision 4 (docs/design/DOUBLES.md, "Where it goes").
set -eu

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
HAIKU=/home/nickr/r5os/haiku
SRCROOT=/home/nickr/r5os/vkquake2-build
MESAROOT=/home/nickr/r5os/mesa-build

# shellcheck source=/dev/null
. "$ROOT/distro/vkquake2/vkquake2.ref"

LOCAL_FORK="${VKQUAKE2_SRC:-/home/nickr/r5os/vkQuake2-fork}"
TARBALL="$SRCROOT/vkQuake2-${VKQUAKE2_COMMIT}.tar.gz"
WORK="$SRCROOT/work"
OBJ="$SRCROOT/obj"
STAGE="$SRCROOT/pkg"
OUT="$ROOT/distro/packages/x86_64/vkquake2-1.5.10-4-x86_64.hpkg"

BIN="$HAIKU/generated.x86_64/cross-tools-x86_64/bin"
CC="$BIN/x86_64-unknown-haiku-gcc"
CXX="$BIN/x86_64-unknown-haiku-g++"
STRIP="$BIN/x86_64-unknown-haiku-strip"
TOOLDIR="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools"
PKG="$TOOLDIR/package/package"
RC="$TOOLDIR/rc/rc"
XRES="$TOOLDIR/xres"
MIMESET="$TOOLDIR/mimeset"
MIMEDB="$HAIKU/generated.x86_64/objects/common/data/mime_db/mime_db"
export LD_LIBRARY_PATH="$HAIKU/generated.x86_64/objects/linux/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

HEADERS="$MESAROOT/vulkan-headers-r5/install/include"
SYS="$MESAROOT/sysroot"
REL="$HAIKU/generated.x86_64/objects/haiku/x86_64/release"

mkdir -p "$SRCROOT"
rm -rf "$WORK" "$OBJ" "$STAGE"
mkdir -p "$WORK" "$OBJ" "$STAGE/apps/vkQuake2/baseq2" "$STAGE/data/deskbar/menu/Games"

if [[ -d "$LOCAL_FORK/.git" ]] && git -C "$LOCAL_FORK" cat-file -e "${VKQUAKE2_COMMIT}^{commit}" 2>/dev/null; then
	echo "Exporting vkQuake2 ${VKQUAKE2_COMMIT} from local fork $LOCAL_FORK"
	git -C "$LOCAL_FORK" archive "$VKQUAKE2_COMMIT" | tar -x -C "$WORK"
else
	if [[ ! -f "$TARBALL" ]]; then
		REPO_BASE="${VKQUAKE2_URL%.git}"
		echo "Fetching ${REPO_BASE}/archive/${VKQUAKE2_COMMIT}.tar.gz"
		curl -fsSL -o "$TARBALL" "${REPO_BASE}/archive/${VKQUAKE2_COMMIT}.tar.gz"
	fi
	tar -xzf "$TARBALL" --strip-components=1 -C "$WORK"
fi

cp -a "$ROOT/distro/vulkan/include/vulkan/vulkan_r5.h" "$HEADERS/vulkan/vulkan_r5.h"

SYSROOT="$HAIKU/generated.x86_64/cross-tools-x86_64/sysroot"
EXTRA_CFLAGS="--sysroot=$SYSROOT -I$ROOT/distro/ui -I$ROOT/distro/icons -I$HEADERS -I$SYS/develop/headers -fmacro-prefix-map=$WORK/= -fmacro-prefix-map=$ROOT/="
EXTRA_LDFLAGS="--sysroot=$SYSROOT -L$REL/preferences/r5ui -L$REL/preferences/r5icons -L$REL/kits/tracker -L$REL/kits/game -L$REL/kits/media -L$REL/kits -L$REL/kits/network -L$REL/system/libroot -L$SYS/develop/lib"

echo "=== Building R5 First-Start window ==="
"$CXX" -std=c++17 -O2 -DNDEBUG -D_DEFAULT_SOURCE -fno-strict-aliasing $EXTRA_CFLAGS -I"$WORK/r5" \
	-c -o "$OBJ/r5_first_start.o" "$ROOT/distro/vkquake2/r5_first_start.cpp"

echo "=== Building vkQuake2 from fork commit $VKQUAKE2_COMMIT ==="
make -C "$WORK" -f r5/Makefile -j"$(nproc)" \
	CC="$CC" \
	CXX="$CXX" \
	BUILD_DIR="$OBJ" \
	OUT_DIR="$STAGE/apps/vkQuake2" \
	EXTRA_CFLAGS="$EXTRA_CFLAGS" \
	EXTRA_LDFLAGS="$EXTRA_LDFLAGS" \
	EXTRA_CLIENT_OBJS="$OBJ/r5_first_start.o" \
	EXTRA_CLIENT_LIBS="-lr5ui -lr5icons -ltracker"

echo "=== Stripping, attaching R5 resources/icon, and packaging ==="
"$STRIP" "$STAGE/apps/vkQuake2/vkQuake2" \
	"$STAGE/apps/vkQuake2/ref_vk.so" \
	"$STAGE/apps/vkQuake2/ref_soft.so" \
	"$STAGE/apps/vkQuake2/baseq2/gamex64.so"

cp "$ROOT/distro/vkquake2/vkQuake2.rdef" "$OBJ/vkQuake2.rdef"
sed -i 's/\r$//' "$OBJ/vkQuake2.rdef"
"$RC" -o "$OBJ/vkQuake2.rsrc" "$OBJ/vkQuake2.rdef"
"$XRES" -o "$STAGE/apps/vkQuake2/vkQuake2" "$OBJ/vkQuake2.rsrc"
"$MIMESET" --mimedb "$MIMEDB" -f "$STAGE/apps/vkQuake2/vkQuake2"

ln -sf ../../../../apps/vkQuake2/vkQuake2 "$STAGE/data/deskbar/menu/Games/vkQuake2"

if strings "$STAGE/apps/vkQuake2/vkQuake2" \
		"$STAGE/apps/vkQuake2/ref_vk.so" \
		"$STAGE/apps/vkQuake2/ref_soft.so" \
		"$STAGE/apps/vkQuake2/baseq2/gamex64.so" | grep -q '/home/nickr'; then
	echo "ERROR: build path leaked into vkQuake2 binary" >&2
	exit 1
fi

cat > "$STAGE/.PackageInfo" <<'EOF'
name		vkquake2
version		1.5.10-4
architecture	x86_64
summary		"Quake II with Vulkan renderer (R5 Vulkan demo)"
description	"vkQuake2 with native R5 Vulkan WSI (VK_RFIVE_view_surface), BSoundPlayer audio, automatic fallback to the software renderer, and a first-start setup window for the official Quake II demo or your own game data."
packager	"R5OS"
vendor		"R5OS"
licenses {
	"GNU GPL v2"
	"MIT"
}
copyrights {
	"1997-2001 id Software, Inc."
	"2018-2026 Krzysztof Kondrak (vkQuake2)"
	"2026 R5OS Contributors"
}
provides {
	vkquake2 = 1.5.10
	app:vkQuake2 = 1.5.10
}
requires {
	haiku
	vulkan_loader
}
EOF

mkdir -p "$(dirname "$OUT")"
"$PKG" create -C "$STAGE" "$OUT"
"$PKG" info "$OUT"
echo "created $OUT"
