#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of the Intel front end of the R5 DRM library (step I3a of
# docs/design/INTEL-GPU-PLAN.md), in WSL. Uses the libdrm 2.4.134 headers
# of the R5 sysroot (read only), builds into a temp folder, and never
# touches the shared Haiku tree. Also builds and runs the fence-page test
# against the changed common part, to show the AMD path still passes.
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
	-Wno-missing-field-initializers -DR5_HOST_TEST -D_GNU_SOURCE)
for f in r5_translate r5_translate_i915 r5_translate_xe; do
	gcc "${CFLAGS[@]}" "${INC[@]}" -c -o "$OUT/$f.o" \
		"$WIN/distro/graphics/libdrm-r5/$f.c"
done
gcc "${CFLAGS[@]}" "${INC[@]}" -c -o "$OUT/test.o" "$WIN/scripts/test-r5-i915.c"
gcc -o "$OUT/test-r5-i915" "$OUT/test.o" "$OUT/r5_translate.o" \
	"$OUT/r5_translate_i915.o" "$OUT/r5_translate_xe.o" -lpthread \
	-Wl,--unresolved-symbols=ignore-in-object-files
"$OUT/test-r5-i915"

# The AMD side: the fence-page test against the same common part.
gcc -std=c11 -O2 -Wall -DR5_HOST_TEST -D_GNU_SOURCE "${INC[@]}" \
	-c -o "$OUT/fence.o" "$WIN/scripts/test-r5-fence-page.c"
gcc -o "$OUT/test-r5-fence-page" "$OUT/fence.o" "$OUT/r5_translate.o" \
	"$OUT/r5_translate_i915.o" "$OUT/r5_translate_xe.o" -lpthread \
	-Wl,--unresolved-symbols=ignore-in-object-files
"$OUT/test-r5-fence-page" 2>/dev/null
