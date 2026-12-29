#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The Graphics Kit (distro/graphics/lib) on the host, on Lavapipe: the real
# library with a small libbe (graphics-host/GraphicsHostKit.h) and a layer
# that gives VK_RFIVE_view_surface and makes a device go wrong
# (graphics-host/VulkanShim.cpp). After that VulkanTeapot --window, also with
# a device that goes away at each Vulkan call it makes (TeapotLost.cpp).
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
# Only what the headers of BVideoPicture name; test-media-encoder.sh tests it.
cat > "$dir/include/MediaDefs.h" <<'END'
#pragma once
#include "GraphicsHostKit.h"
struct media_header { bigtime_t start_time; };
END
cat > "$dir/include/MediaTrack.h" <<'END'
#pragma once
class BMediaTrack {
public:
	virtual status_t Perform(int32 selector, void* data) = 0;
	virtual ~BMediaTrack() {}
};
END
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
	-I "$dir/include" -I "$HOST" -I "$KIT"
	-I "$ROOT/distro/media/headers/private/media" -isystem "$HEADERS")
sources=("$KIT"/{GPUDevice,VideoPicture,VideoView,VulkanView}.cpp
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

	# Only the calls that VulkanWindow.cpp makes itself get another name.
	calls=$(sed -n 's/^LOSE(\(vk[A-Za-z]*\),.*/\1/p' "$HOST/TeapotLost.cpp")
	calls="$calls vkCreateFramebuffer"
	rename=()
	for call in $calls vkCmdDrawIndexed; do
		rename+=(--redefine-sym "$call=lose_$call")
	done
	g++ "${flags[@]}" -I "$TEA" -c -o "$dir/window.o" "$TEA/VulkanWindow.cpp"
	objcopy "${rename[@]}" "$dir/window.o"
	g++ "${flags[@]}" -o "$dir/teapot-lost" "$HOST/TeapotLost.cpp" \
		"$dir/window.o" "$dir/teapot.o" "$dir/pixels.o" "${sources[@]}" \
		"$dir/shared.o" "$VULKAN" -pthread
	lose_one() {
		out=$dir/lost-$1
		TEAPOT_LOSE=$1 timeout 60 "$dir/teapot-lost" --window --seconds 1 \
			> "$out" 2>&1 && grep -q '^window fps .* frames [1-9]' "$out" \
			&& grep -q '^device lost yes' "$out" && ! grep -q FAIL "$out" \
			&& echo "teapot, lost in $1: ok" && return
		echo "FAILED teapot, lost in $1"
		cat "$out"
		return 1
	}
	export dir
	export -f lose_one
	printf '%s\n' $calls size submit \
		| xargs -P 4 -I {} bash -c 'lose_one "$1"' _ {} || failed=1
fi
[ $failed -eq 0 ] && echo ok || echo FAILED
exit $failed
