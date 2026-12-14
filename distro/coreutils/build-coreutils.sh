#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Cross-build GNU coreutils 9.11 the way HaikuPorts' coreutils-9.11-2 recipe
# does, with one difference: `uname -o` prints "R5" instead of "Haiku"
# (#5448). `uname -s` stays "Haiku": it comes from libroot's uname(), which
# this build does not touch, and configure scripts, config.guess and
# HaikuPorts recipes test for that name.
#
# coreutils prints HOST_OPERATING_SYSTEM for `uname -o`, a string gnulib's
# m4/host-os.m4 fixes at configure time (host "haiku" becomes "Haiku").
# configure takes the cache variable gl_cv_host_operating_system, so the R5
# value is set without changing a line of coreutils.
#
# Everything else is HaikuPorts' recipe, sys-apps/coreutils/coreutils-9.11
# .recipe at haikuports commit 3cf2696a2dae (revision 2): the same upstream
# tarball, the same patchset, the same PATCH() sed, CPPFLAGS, LIBS and
# configure options, the same commands in the package. The patchset is
# fetched from that commit by sha256, not copied into this repository.
#
# coreutils is GPL-3.0-or-later and stays a separate set of programs; no R5
# code is linked into it. Licence report: docs/LICENSING.md, "coreutils".
#
# Run in WSL after a Haiku build (it needs the cross tools, libroot, libbsd
# and libgnu from the tree). Output: distro/packages/x86_64/coreutils-
# <ver>-<rev>-x86_64.hpkg and, beside it, the source tarball and the
# patchset, which are published in the same GitHub Release (GPL-3.0
# section 6: the corresponding source at the same place as the binary).
# Publishing follows distro/packages/README.md and needs the owner's OK.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
HAIKU=${HAIKU:-/home/nickr/r5os/haiku}
SRCROOT=${SRCROOT:-/home/nickr/r5os/coreutils-build}

UPSTREAM_VER=9.11
# The R5 version sorts above HaikuPorts' 9.11-2 (a longer version with the
# same 9.11 start is newer), like wpa_supplicant-2.11.r5.N. A HaikuPorts
# 9.12 would sort above it; the image keeps this one through
# scripts/pin-haikuports-list.sh.
VER=${UPSTREAM_VER}.r5.1
REV=1
OS_NAME=R5

TARBALL_NAME="coreutils-${UPSTREAM_VER}.tar.xz"
TARBALL="$SRCROOT/$TARBALL_NAME"
URL="https://ftp.gnu.org/gnu/coreutils/${TARBALL_NAME}"
SHA=394024eda0a5955217ceda9cd1201e65dc8fa3aa29c2951135a49521d57c3cc3

HP_COMMIT=3cf2696a2dae82a787fff7688bb972d5c74ea5c6
PATCHSET_NAME="coreutils-${UPSTREAM_VER}.patchset"
PATCHSET="$SRCROOT/$PATCHSET_NAME"
PATCHSET_URL="https://raw.githubusercontent.com/haikuports/haikuports/${HP_COMMIT}/sys-apps/coreutils/patches/${PATCHSET_NAME}"
PATCHSET_SHA=3be06e850b38c6835ede7dfd0e6971e2aff9ef92bdb86111eef603f046ba4fef

PRISTINE="$SRCROOT/coreutils-${UPSTREAM_VER}"
WORK="$SRCROOT/build"
INSTALL_ROOT="$SRCROOT/install"
STAGE="$SRCROOT/coreutils-pkg"
OUT_DIR="$ROOT/distro/packages/x86_64"
OUT="$OUT_DIR/coreutils-${VER}-${REV}-x86_64.hpkg"

CROSS="$HAIKU/generated.x86_64/cross-tools-x86_64/bin"
TRIPLET=x86_64-unknown-haiku
CC="$CROSS/$TRIPLET-gcc"
AR="$CROSS/$TRIPLET-ar"
RANLIB="$CROSS/$TRIPLET-ranlib"
STRIP="$CROSS/$TRIPLET-strip"
READELF="$CROSS/$TRIPLET-readelf"
STRINGS="$CROSS/$TRIPLET-strings"
REL="$HAIKU/generated.x86_64/objects/haiku/x86_64/release"
PKG="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package/package"

# The commands of the recipe's PROVIDES, in its order. df, pinky, users and
# who are not installed (--enable-no-install-program); hostid and nice are
# not built (patchset). hostname, kill and uptime are added.
COMMANDS=(
	"[" b2sum base32 base64 basename basenc cat chgrp chmod chown chroot
	cksum comm cp csplit cut date dd dir dircolors dirname du echo env
	expand expr factor false fmt fold groups head hostname id install join
	kill link ln logname ls md5sum mkdir mkfifo mknod mktemp mv nice nl
	nohup nproc numfmt od paste pathchk pr printenv printf ptx pwd readlink
	realpath rm rmdir seq sha1sum sha224sum sha256sum sha384sum sha512sum
	shred shuf sleep sort split stat stdbuf stty sum sync tac tail tee test
	timeout touch tr true truncate tsort tty uname unexpand uniq unlink
	uptime vdir wc whoami yes
)

for tool in "$CC" "$AR" "$RANLIB" "$STRIP" "$READELF" "$STRINGS" "$PKG"; do
	if [[ ! -x "$tool" ]]; then
		echo "ERROR: missing $tool (build the Haiku tree first)" >&2
		exit 1
	fi
done
for lib in "$REL/libs/bsd/libbsd.so" "$REL/libs/gnu/libgnu.so"; do
	if [[ ! -e "$lib" ]]; then
		echo "ERROR: missing $lib (build the Haiku tree first)" >&2
		exit 1
	fi
done

fetch() {
	local url="$1" file="$2" sha="$3"
	if ! echo "$sha  $file" | sha256sum -c --status 2>/dev/null; then
		curl -fL --retry 3 -o "$file" "$url"
	fi
	echo "$sha  $file" | sha256sum -c -
}

mkdir -p "$SRCROOT" "$OUT_DIR"
fetch "$URL" "$TARBALL" "$SHA"
fetch "$PATCHSET_URL" "$PATCHSET" "$PATCHSET_SHA"
rm -rf "$PRISTINE"
tar -xJf "$TARBALL" -C "$SRCROOT"
[[ -f "$PRISTINE/src/uname.c" ]] \
	|| { echo "ERROR: src/uname.c missing in the tarball" >&2; exit 1; }

# --- HaikuPorts' patches and PATCH(), unchanged ---
patch -d "$PRISTINE" -p1 --forward --batch < "$PATCHSET"
sed -i -e 's|O_NOCACHE|DD_NOCACHE|g' "$PRISTINE/src/dd.c"

# --- HaikuPorts' BUILD(), as a cross build. The directories are the ones
# haikuporter's runConfigure passes for a system package. ---
rm -rf "$WORK" "$INSTALL_ROOT"
mkdir -p "$WORK"
(
	cd "$WORK"
	CC="$CC" AR="$AR" RANLIB="$RANLIB" \
	CPPFLAGS="-Dst_birthtim=st_crtim" \
	CFLAGS="-O2 -fmacro-prefix-map=$PRISTINE/= -fdebug-prefix-map=$PRISTINE/=" \
	LDFLAGS="-L$REL/system/libroot -L$REL/libs/bsd -L$REL/libs/gnu" \
	LIBS="-lgnu -lbsd" \
	FORCE_UNSAFE_CONFIGURE=1 \
	gnulib_cv_have_boot_time=yes \
	gl_cv_host_operating_system="$OS_NAME" \
	"$PRISTINE/configure" \
		--host="$TRIPLET" \
		--prefix=/boot/system \
		--exec-prefix=/boot/system \
		--bindir=/boot/system/bin \
		--sbindir=/boot/system/bin \
		--libdir=/boot/system/lib \
		--libexecdir=/boot/system/lib \
		--includedir=/boot/system/develop/headers \
		--datarootdir=/boot/system/data \
		--datadir=/boot/system/data \
		--sysconfdir=/boot/system/settings \
		--localstatedir=/boot/system/var \
		--sharedstatedir=/boot/system/var \
		--docdir=/boot/system/documentation/packages/coreutils \
		--infodir=/boot/system/documentation/info \
		--mandir=/boot/system/documentation/man \
		--without-included-regex \
		--disable-rpath --with-gnu-ld \
		--enable-no-install-program=df,pinky,users,who \
		--enable-install-program=hostname,kill,uptime
)

# The one R5 difference must be in config.h; the kernel name is not set
# here at all (src/uname.c prints utsname.sysname for -s).
if ! grep -q "^#define HOST_OPERATING_SYSTEM \"$OS_NAME\"$" "$WORK/lib/config.h"; then
	echo "ERROR: HOST_OPERATING_SYSTEM is not \"$OS_NAME\" in config.h:" >&2
	grep HOST_OPERATING_SYSTEM "$WORK/lib/config.h" >&2 || true
	exit 1
fi

touch "$PRISTINE"/doc/*.info
make -C "$WORK" -j"$(nproc)"
make -C "$WORK" install DESTDIR="$INSTALL_ROOT"
SYS="$INSTALL_ROOT/boot/system"

# --- checks on what was built ---
for cmd in "${COMMANDS[@]}"; do
	[[ -x "$SYS/bin/$cmd" ]] || { echo "ERROR: $cmd not installed" >&2; exit 1; }
done
for cmd in "$SYS"/bin/*; do
	name="$(basename "$cmd")"
	found=0
	for want in "${COMMANDS[@]}"; do
		[[ "$name" == "$want" ]] && found=1 && break
	done
	if [[ "$found" -eq 0 ]]; then
		echo "ERROR: $name is installed but not in the recipe's command list" >&2
		exit 1
	fi
done
for cmd in "$SYS"/bin/*; do
	"$STRIP" "$cmd"
done
find "$SYS/lib" -name '*.so' -exec "$STRIP" --strip-unneeded {} +
if grep -rlaq "/home/" "$SYS/bin" "$SYS/lib"; then
	echo "ERROR: host build path leaked into the binaries" >&2
	exit 1
fi
needed="$("$READELF" -d "$SYS/bin/uname" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | sort | tr '\n' ' ')"
echo "uname NEEDED: $needed"
for lib in $needed; do
	case "$lib" in
		libroot.so|libbsd.so|libgnu.so|libgcc_s.so.1) ;;
		*) echo "ERROR: unexpected NEEDED $lib" >&2; exit 1 ;;
	esac
done
uname_strings="$("$STRINGS" -a -n 2 "$SYS/bin/uname")"
if ! grep -qx "$OS_NAME" <<< "$uname_strings"; then
	echo "ERROR: \"$OS_NAME\" is not in uname" >&2
	exit 1
fi

# --- package ---
COPYRIGHT_LINE="$(grep -m1 -o 'Copyright (C) [0-9-]* Free Software Foundation, Inc\.' \
	"$PRISTINE/src/uname.c" | sed 's/^Copyright (C) //')"
[[ -n "$COPYRIGHT_LINE" ]] || { echo "ERROR: no copyright line in src/uname.c" >&2; exit 1; }
rm -rf "$STAGE"
mkdir -p "$STAGE"
# Everything make install wrote, as haikuporter packs it.
cp -a "$SYS/." "$STAGE/"
mkdir -p "$STAGE/data/licenses" "$STAGE/documentation/packages/coreutils"
rm -f "$STAGE/documentation/info/dir"
cp -f "$PRISTINE/COPYING" "$STAGE/data/licenses/coreutils"
cp -f "$PRISTINE/AUTHORS" "$PRISTINE/THANKS" "$STAGE/documentation/packages/coreutils/"
cat > "$STAGE/documentation/packages/coreutils/SOURCE.txt" <<EOF
GNU coreutils ${UPSTREAM_VER}, GPL-3.0-or-later.
Tarball: ${URL}
  sha256 ${SHA}
Patches: HaikuPorts ${PATCHSET_NAME}, haikuports commit ${HP_COMMIT}
  ${PATCHSET_URL}
  sha256 ${PATCHSET_SHA}
The tarball and the patchset are assets of the GitHub Release
pkg-coreutils-${VER}-${REV} of https://github.com/r5-operating-system/r5os,
next to this package. Recipe: distro/coreutils/build-coreutils.sh in that
repository. It builds what HaikuPorts' coreutils-${UPSTREAM_VER}-2 builds,
and sets gl_cv_host_operating_system=${OS_NAME} so that uname -o prints ${OS_NAME}.
EOF

provides=""
for cmd in "${COMMANDS[@]}"; do
	provides+=$'\t'"cmd:${cmd} = ${VER} compat >= 8"$'\n'
done
cat > "$STAGE/.PackageInfo" <<EOF
name			coreutils
version			${VER}-${REV}
architecture		x86_64
summary			"Standard GNU core utilities"
description		"GNU coreutils ${UPSTREAM_VER} with HaikuPorts' patches, built by R5. uname -o prints ${OS_NAME}; uname -s prints Haiku."
packager		"R5OS <r5os@localhost>"
vendor			"R5OS"
copyrights {
	"${COPYRIGHT_LINE}"
}
licenses {
	"coreutils"
}
provides {
	coreutils = ${VER} compat >= 8
${provides}}
requires {
	haiku
}
EOF

# Every cmd: the package provides is in bin, and the licence it names is in
# data/licenses (package create refuses a licence the package lacks).
cmds=$(sed -n 's/^\tcmd:\(.*\) = .*/\1/p' "$STAGE/.PackageInfo")
while IFS= read -r cmd; do
	[[ -x "$STAGE/bin/$cmd" ]] || { echo "ERROR: provides cmd:$cmd but no bin/$cmd" >&2; exit 1; }
done <<< "$cmds"
[[ -s "$STAGE/data/licenses/coreutils" ]] || { echo "ERROR: licence file missing" >&2; exit 1; }

rm -f "$OUT"
"$PKG" create -C "$STAGE" "$OUT"
# The corresponding source goes into the same GitHub Release.
cp -f "$TARBALL" "$OUT_DIR/$TARBALL_NAME"
cp -f "$PATCHSET" "$OUT_DIR/$PATCHSET_NAME"
echo "created $OUT"
sha256sum "$OUT" "$OUT_DIR/$TARBALL_NAME" "$OUT_DIR/$PATCHSET_NAME"
