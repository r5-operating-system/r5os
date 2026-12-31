#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# The FFmpeg add-on of the Media Kit on the host: the encoder with a buffer of
# 3 MiB in one call (test-media-encoder.cpp), files that are saved and read
# back (test-media-file.cpp), and video on the graphics card that goes on with
# the processor (test-media-video.cpp; arguments are for this one). At the end
# pictures that go from the decoder to BVideoView of the Graphics Kit without a
# copy (test-video-view.cpp, with the window and the Vulkan of
# test-vulkan-view.sh, on Lavapipe), and MediaPlayer's choice between those
# and pixels (test-video-supplier.cpp). r5-video-test compares films of the
# card with those of the processor (test-r5-films.cpp), and the add-on checks a
# card with short films first (test-media-video.cpp --check). It needs an FFmpeg for the host, version 6 or 8, with the encoders aac, ac3, flac,
# pcm_f32le, pcm_s16le, mjpeg, mpeg1video, mpeg2video, mpeg4 and ffv1. FFMPEG names
# the folder it is installed in; without it pkg-config
# finds the one of the computer. HAIKU names a Haiku tree, for Utilities.h.
# VULKAN_HEADERS and LVP_ICD are the ones of test-vulkan-view.sh.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
PLUGIN=src/add-ons/media/plugins/ffmpeg
R5=$ROOT/distro/media/$PLUGIN
HAIKU=${HAIKU:-$ROOT/haiku}
if [ -n "${FFMPEG:-}" ]; then
	export PKG_CONFIG_PATH="$FFMPEG/lib/pkgconfig" LD_LIBRARY_PATH="$FFMPEG/lib"
fi
HEADERS=${VULKAN_HEADERS:-$HOME/r5os/mesa-build/vulkan-headers-r5/install/include}
VULKAN=$(ldconfig -p | sed -n 's/.*libvulkan.so.1 .*x86-64.* => //p' | head -1)
KIT=$ROOT/distro/graphics/lib
PLAYER=$ROOT/distro/rest/src/apps/mediaplayer
HOST=$ROOT/scripts/graphics-host
FILMS=$ROOT/distro/graphics/src/bin/r5-video-test
include=$(pkg-config --variable=includedir libavcodec)
libs=$(pkg-config --libs libavformat libavfilter libavcodec libswscale libswresample libavutil)
dir=$(mktemp -d)
trap 'rm -rf "${dir:?}"' EXIT

# Two devices, because one test pretends that the second one is a card.
cp "${LVP_ICD:-/usr/share/vulkan/icd.d/lvp_icd.json}" "$dir/one.json"
cp "$dir/one.json" "$dir/two.json"
export VK_DRIVER_FILES="$dir/one.json:$dir/two.json"

# All headers of Haiku are the one of the test. They are made here, because
# String.h and string.h are one file on a Windows disk.
mkdir "$dir/kit"
for header in Application AutoDeleter Autolock Bitmap ByteOrder CodecTable Debug \
		DecoderPlugin DemuxerTable EncoderPlugin EncoderTable FindDirectory GraphicsDefs Locker MediaDefs \
		MediaFormats MediaIO OS Path ReaderPlugin Roster String SupportDefs WriterPlugin \
		driver_settings gfx_util MediaMisc ServerInterface MediaNode Alert Errors MediaTrack Message Messenger View Window; do
	echo '#include "MediaHostKit.h"' > "$dir/kit/$header.h"
done
cp "$HAIKU/$PLUGIN/Utilities.h" "$dir/kit/"

flags=(-I "$dir/kit" -I "$ROOT/scripts/media-host" -I "$R5"
	-I "$ROOT/distro/media/headers/private/media" -I "$KIT" -I "$HOST" -isystem "$HEADERS"
	-DVK_USE_PLATFORM_VIEW_RFIVE -Ddlopen=shim_dlopen -Ddlsym=shim_dlsym -isystem "$include"
	-iquote "$PLAYER/media_node_framework/video" -iquote "$PLAYER/supplier"
	-iquote "$FILMS" -I "$ROOT/distro/graphics/headers/private/r5gpu"
	'-DR5_GPU_NODE_DIR="r5-gpu-nodes"')
for lib in avcodec avfilter avformat avutil swscale swresample; do
	flags+=(-idirafter "$include/lib$lib")
done
compile() {
	# the tests start a counter high and look at what is private
	g++ -std=c++17 -g -fno-access-control -Wall -Wno-multichar -Werror -D__STDC_CONSTANT_MACROS \
		-fsanitize=address,undefined "${flags[@]}" -include dlfcn.h -include VulkanShim.h \
		-c -o "$dir/$(basename "$1").o" "$1"
}
link() {
	local test=$1 objects=()
	shift
	for name in "$test" "$@" "${kit[@]}"; do
		objects+=("$dir/$name.cpp.o")
	done
	# shellcheck disable=SC2086
	g++ -fsanitize=address,undefined -o "$dir/$test" "${objects[@]}" "$VULKAN" -pthread $libs
}
# Waits for what runs next to each other, and stops when one of them failed.
jobs=()
together() {
	local job failed=0
	for job in "${jobs[@]}"; do
		wait "$job" || failed=1
	done
	jobs=()
	[ $failed -eq 0 ] || exit 1
}

kit=(GPUDevice SharedDevice VideoPicture VideoView VulkanView GraphicsHostKit VulkanShim)
decoder=(AVCodecDecoder DecodedPicture HDRColors HDRPicture HardwareVideo VideoCheck VideoChecksum)
for source in "$KIT"/{GPUDevice,SharedDevice,VideoPicture,VideoView,VulkanView}.cpp \
		"$HOST"/{GraphicsHostKit,VulkanShim}.cpp \
		"$R5"/{AVCodecDecoder,AVCodecEncoder,AVFormatWriter,DecodedPicture,HDRColors,HDRPicture,HardwareVideo,VideoCheck,VideoChecksum}.cpp \
		"$ROOT"/scripts/test-{media-encoder,media-file,media-video,r5-films,video-supplier,video-view}.cpp \
		"$PLAYER"/media_node_framework/video/VideoSupplier.cpp \
		"$PLAYER"/supplier/{ProxyVideoSupplier,VideoTrackSupplier}.cpp; do
	compile "$source" &
	jobs+=($!)
done
together
link test-media-encoder AVCodecEncoder &
jobs+=($!)
link test-media-file "${decoder[@]}" AVCodecEncoder AVFormatWriter &
jobs+=($!)
# This one includes HardwareVideo.cpp and VideoCheck.cpp.
link test-media-video AVCodecDecoder DecodedPicture HDRColors HDRPicture VideoChecksum &
jobs+=($!)
link test-r5-films HardwareVideo &
jobs+=($!)
link test-video-view "${decoder[@]}" &
jobs+=($!)
link test-video-supplier ProxyVideoSupplier VideoSupplier VideoTrackSupplier &
jobs+=($!)
together

if [ $# -eq 0 ]; then
	"$dir/test-media-encoder" &
	jobs+=($!)
	"$dir/test-media-file" &
	jobs+=($!)
	"$dir/test-video-supplier" &
	jobs+=($!)
	ASAN_OPTIONS=detect_leaks=0 "$dir/test-r5-films" &
	jobs+=($!)
	for test in $("$dir/test-video-view" --list); do
		# Lavapipe keeps some memory when the program ends.
		ASAN_OPTIONS=detect_leaks=0 timeout 100 "$dir/test-video-view" "$test" &
		jobs+=($!)
	done
	if pkg-config --atleast-version=60 libavutil; then
		mkdir "$dir/check"
		ASAN_OPTIONS=detect_leaks=0 "$dir/test-media-video" --check "$dir/check" &
		jobs+=($!)
	fi
fi
"$dir/test-media-video" "$@" &
jobs+=($!)
together
