#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The Graphics Kit (distro/graphics/lib) on the host, on Lavapipe: the real
# library with a small libbe (graphics-host/GraphicsHostKit.h) and a layer
# that gives VK_RFIVE_view_surface and makes a device go wrong
# (graphics-host/VulkanShim.cpp). After that VulkanTeapot --window.
#
# VULKAN_HEADERS is a folder with vulkan/vulkan.h (1.4.367) and vulkan_r5.h.
# LVP_ICD is the ICD file of Lavapipe. Arguments are the names of tests.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
HEADERS=${VULKAN_HEADERS:-$HOME/r5os/mesa-build/vulkan-headers-r5/install/include}
ICD=${LVP_ICD:-/usr/share/vulkan/icd.d/lvp_icd.json}
VULKAN=$(ldconfig -p | sed -n 's/.*libvulkan.so.1 .*x86-64.* => //p' | head -1)
KIT=$ROOT/distro/graphics/lib
HOST=$ROOT/scripts/graphics-host
dir=$(mktemp -d)
trap 'rm -rf "${dir:?}"' EXIT

mkdir "$dir/include"
for name in Alert Application Autolock Bitmap Errors Locker Message Messenger \
	OS SupportDefs View Window; do
	echo '#include "GraphicsHostKit.h"' > "$dir/include/$name.h"
done
# Two devices that are the same Lavapipe: a test can call one of them a GPU.
cp "$ICD" "$dir/one.json"
cp "$ICD" "$dir/two.json"
export VK_DRIVER_FILES="$dir/one.json:$dir/two.json"
# Lavapipe keeps some memory when the program ends.
export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0}
# Lavapipe is not built for the thread check, which does not see its locks and
# then reports what two threads do inside it. The kit is checked in full.
export TSAN_OPTIONS=${TSAN_OPTIONS:-ignore_noninstrumented_modules=1}

flags=(-std=c++17 -g -Wall -Wextra -Wno-unused-parameter -Wno-multichar
	-Wno-missing-field-initializers -Werror
	"-fsanitize=${SANITIZE:-address,undefined}" -DVK_USE_PLATFORM_VIEW_RFIVE
	-Ddlopen=shim_dlopen -Ddlsym=shim_dlsym
	-I "$dir/include" -I "$HOST" -I "$KIT" -isystem "$HEADERS")
sources=("$KIT"/GPUDevice.cpp "$KIT"/VulkanView.cpp
	"$HOST"/GraphicsHostKit.cpp "$HOST"/VulkanShim.cpp)
g++ "${flags[@]}" -include dlfcn.h -include VulkanShim.h \
	-c -o "$dir/shared.o" "$KIT/SharedDevice.cpp"
g++ "${flags[@]}" -o "$dir/test" "$ROOT/scripts/test-vulkan-view.cpp" \
	"${sources[@]}" "$dir/shared.o" "$VULKAN" -pthread

# What the kit knows about a device that was lost stays for the whole program,
# so each test is a program.
tests=("$@")
[ $# -gt 0 ] || mapfile -t tests < <("$dir/test" --list)
failed=0
for name in "${tests[@]}"; do
	timeout 120 "$dir/test" "$name" || { echo "FAILED $name ($?)"; failed=1; }
done

if [ $# -eq 0 ]; then
	TEA=$ROOT/distro/apps/vulkanteapot
	g++ "${flags[@]}" -Wno-error -w -c -o "$dir/teapot.o" "$TEA/VulkanTeapot.cpp"
	g++ "${flags[@]}" -w -c -o "$dir/pixels.o" -x c++ "$TEA/r5_pixels.c"
	g++ "${flags[@]}" -I "$TEA" -o "$dir/teapot" "$TEA/VulkanWindow.cpp" \
		"$dir/teapot.o" "$dir/pixels.o" "${sources[@]}" "$dir/shared.o" \
		"$VULKAN" -pthread
	for mode in --window --mailbox --immediate; do
		timeout 60 "$dir/teapot" $mode --seconds 1 > "$dir/out" 2>&1 \
			|| failed=1
		cat "$dir/out"
		grep -q '^window fps [1-9]' "$dir/out" || failed=1
		grep -q '^device lost no' "$dir/out" || failed=1
		if grep -q FAIL "$dir/out"; then failed=1; fi
	done
fi
[ $failed -eq 0 ] && echo ok || echo FAILED
exit $failed
