#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# r5-video-test on a stand-in Vulkan loader (test-r5-video-test.cpp): what it
# prints and its exit code with and without a video engine.
# VULKAN_HEADERS names the folder with vulkan/vulkan.h.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
VULKAN_HEADERS=${VULKAN_HEADERS:-$HOME/r5os/mesa-build/vulkan-headers-r5/install/include}
dir=$(mktemp -d)
trap 'rm -rf "${dir:?}"' EXIT
# The films are tested by test-media-encoder.sh, which has an FFmpeg.
echo 'int test_films(char**, int) { return 1; }' > "$dir/films.cpp"
g++ -Wall -Wextra -Werror -g -fsanitize=address,undefined -isystem "$VULKAN_HEADERS" \
	-o "$dir/test" "$ROOT/distro/graphics/src/bin/r5-video-test/r5-video-test.cpp" \
	"$dir/films.cpp" -ldl
g++ -Wall -Wextra -Werror -g -shared -fPIC -isystem "$VULKAN_HEADERS" \
	-o "$dir/libvulkan.so.1" "$ROOT/scripts/test-r5-video-test.cpp"
bad=0

# expect <mode> <exit code> <the whole output>
expect() {
	local out code=0
	out=$(FAKE_VIDEO=$1 LD_LIBRARY_PATH=$dir "$dir/test") || code=$?
	if [ "$code" = "$2" ] && [ "$out" = "$3" ]; then
		echo "ok $1"
	else
		printf 'FAIL %s: exit %s\n%s\n' "$1" "$code" "$out"
		bad=1
	fi
}

device='video-test: device "stand-in"'
nothing='video-test: no video engine
destroyed'
expect none 2 "$device
$nothing"
expect off 2 "$device
$nothing"
expect nocall 2 "$device
$nothing"
expect empty 2 "$nothing"
expect fail 1 "video-test: FAIL vkCreateInstance (-9)"
expect vcn 0 "$device
video-test: h264 8 bit up to 4096x4096, level 5.2, 17 pictures kept
video-test: h265 8 bit up to 8192x4352, level 6.1, 17 pictures kept
video-test: h265 10 bit up to 8192x4352, level 6.1, 17 pictures kept
video-test: vp9 8 bit up to 8192x4352, level 6.1, 17 pictures kept
video-test: 4 formats
destroyed"
expect free 0 "$device
video-test: vp9 8 bit up to 8192x4352, level 6.1, 17 pictures kept
video-test: 1 formats
destroyed"
exit $bad
