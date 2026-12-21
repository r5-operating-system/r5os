#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of the stand-in fds of the R5 DRM library (#5642), in WSL or on
# any Linux host. Uses the libdrm headers of the R5 sysroot (read only),
# builds into a temp folder, and never touches the shared Haiku tree.
set -eu
ROOT=/home/nickr/r5os
SYSROOT=${R5_SYSROOT:-$ROOT/r5-sysroot/include}
WIN="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
# libdrm's own build gives drm_public; outside it the stub is enough.
mkdir -p "$OUT/stub"
echo '#define drm_public' > "$OUT/stub/libdrm_macros.h"
INC=(-I"$WIN/distro/graphics/headers/private/r5gpu"
	-I"$WIN/distro/graphics/libdrm-r5" -I"$OUT/stub"
	-I"$SYSROOT" -I"$SYSROOT/libdrm")
CFLAGS=(-std=c11 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare
	-Wno-missing-field-initializers -Wno-unused-function -DR5_HOST_TEST
	-D_GNU_SOURCE)
gcc "${CFLAGS[@]}" "${INC[@]}" -o "$OUT/test-r5-share-fd" \
	"$WIN/scripts/test-r5-share-fd.c" -lpthread \
	-Wl,--unresolved-symbols=ignore-in-object-files
"$OUT/test-r5-share-fd"
