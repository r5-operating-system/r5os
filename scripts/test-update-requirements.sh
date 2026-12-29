#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Which new packages an update brings along, on the build computer. Needs the
# host libraries of a Haiku build (libpackage_build.so).
#
#   bash scripts/test-update-requirements.sh
#   bash scripts/test-update-requirements.sh --list < LIST
#
# With --list it also checks that the packages of a list (package_links.py,
# as_text()) have everything they require. R5_HAIKU is the Haiku tree.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
HAIKU="${R5_HAIKU:-$HOME/r5os/haiku}"
LIB="$HAIKU/generated.x86_64/objects/linux/lib"
[[ -f "$LIB/libpackage_build.so" ]] || { echo "no $LIB/libpackage_build.so" >&2; exit 2; }
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
H="$HAIKU/headers"
g++ -std=gnu++17 -g -Wall -Wno-multichar -Wno-ctor-dtor-privacy \
	-DHAIKU_HOST_PLATFORM_LINUX -DARCH_x86_64 -D_NO_INLINE_ASM \
	-include "$H/build/BeOSBuildCompatibility.h" \
	-I"$ROOT/distro/update/lib" -I"$H/build" -I"$H/build/os" \
	-I"$H/build/os/support" -I"$H/build/os/storage" -I"$H/build/os/package" \
	-I"$H/build/os/kernel" -I"$H/build/os/app" -I"$H/build/private/shared" \
	-I"$H/build/private/support" \
	"$ROOT/scripts/test-update-requirements.cpp" \
	"$ROOT/distro/update/lib/PackageRequirements.cpp" \
	-o "$out/test" -L"$LIB" -lpackage_build -lbe_build -lroot_build \
	-Wl,-rpath,"$LIB"
"$out/test" "$@" >"$out/log" || { cat "$out/log" >&2; exit 1; }
cat "$out/log"
