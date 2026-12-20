#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The packages and repository files the @r5-raw profile needs, for the
# compile check (docs/design/CI-COMPILE.md), on a tree that never built:
#
#   fetch-packages.sh <repo root>
#
# 1. jam builds the host tools package and package_repo.
# 2. The HaikuPorts repository file that pin-mesa-packages.sh starts from
#    (objects/.../repositories/HaikuPorts). On the WSL tree jam once
#    downloaded it; jam names it by the checksum of the package list, and
#    after the apply that list is R5's pinned one, which HaikuPorts has no
#    repository file for. The list as Haiku has it (git HEAD, before the
#    pin) does: that file is downloaded.
# 3. scripts/pin-mesa-packages.sh itself, unchanged: R5's packages by
#    sha256, the HaikuPorts updates, r5-haikuports.repo and r5-opengl.repo,
#    and the Skia and PDFium staging trees. package_repo finds its build
#    libraries through LD_LIBRARY_PATH (#5544).
set -euo pipefail
ROOT="$(cd "${1:?repo root}" && pwd)"
GEN="$ROOT/haiku/generated.x86_64"
LIST=haiku/build/jam/repositories/HaikuPorts/x86_64

(cd "$GEN" && jam -q -j"$(nproc)" '<build>package' '<build>package_repo')

cache="$GEN/objects/haiku/x86_64/packaging/repositories/HaikuPorts"
sum="$(git -C "$ROOT" show "HEAD:$LIST" | sha256sum | cut -d' ' -f1)"
if [[ "$(cat "$cache.sum" 2>/dev/null)" != "$sum" ]]; then
	mkdir -p "$(dirname "$cache")"
	curl -fsSL --retry 3 -o "$cache" \
		"https://eu.hpkg.haiku-os.org/haikuports/master/build-packages/$sum/repo"
	echo "$sum" > "$cache.sum"
	echo "fetch-packages: HaikuPorts repository $sum"
fi

export LD_LIBRARY_PATH="$GEN/objects/linux/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
bash "$ROOT/scripts/pin-mesa-packages.sh"

# 4. OpenSSL for AirPlay and Bluetooth: apply-airplay.py unpacks it from
#    the packages above into generated.x86_64/r5-openssl, but only when the
#    package tool and the packages are there, which on a fresh tree they
#    were not yet during the apply. The script copies only when needed.
python3 "$ROOT/scripts/apply-airplay.py" "$ROOT/haiku" | grep -i openssl || true

# 5. The R5 Vulkan headers app_server and r5-wsi-test compile with
#    ($HOME/r5os/mesa-build/vulkan-headers-r5/install/include): Khronos
#    Vulkan-Headers 1.4.367 plus R5's vk_icd.h and vulkan_r5.h, as
#    distro/vulkan/build-loader.sh installs them.
VK_URL=https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/v1.4.367.tar.gz
VK_SHA=0df7d58b5df617e0a6a17dec521af459206719f9c7cb12d05d09275597c16f70
vk="$HOME/r5os/mesa-build/vulkan-headers-r5/install/include"
if [[ ! -f "$vk/vulkan/vulkan_core.h" ]]; then
	# shellcheck source=/dev/null
	. "$ROOT/scripts/r5-packages.sh"
	tarball="$(r5_pkg_fetch Vulkan-Headers-1.4.367.tar.gz "$VK_SHA" "$VK_URL")"
	tmp="$(mktemp -d)"
	tar -xzf "$tarball" -C "$tmp"
	mkdir -p "$vk"
	cp -a "$tmp"/Vulkan-Headers-1.4.367/include/. "$vk/"
	rm -rf "$tmp"
fi
cp -a "$ROOT/distro/vulkan/include/vulkan/vk_icd.h" "$ROOT/distro/vulkan/include/vulkan/vulkan_r5.h" \
	"$vk/vulkan/"
echo "fetch-packages: Vulkan headers in $vk"
