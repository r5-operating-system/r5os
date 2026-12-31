#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Runs the shader of a screen in HDR on this computer's Vulkan (llvmpipe is enough) and
# compares it with the standards. VULKAN_HEADERS: where vulkan/vulkan.h is.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
HEADERS="${VULKAN_HEADERS:-$HOME/r5os/mesa-build/vulkan-headers-r5/install/include}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
LIBRARY="$(ldconfig -p | awk '/libvulkan.so.1 .*x86-64/ { print $NF; exit }')"
g++ -std=gnu++17 -O2 -Wall -Wextra -Wno-missing-field-initializers -I"$HEADERS" \
	-I"$ROOT/distro/app_server/compositor" -o "$WORK/test" \
	"$ROOT/scripts/hdr-host/HDRShaderTest.cpp" "$LIBRARY"
"$WORK/test"
