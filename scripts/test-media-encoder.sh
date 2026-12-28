#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# The FFmpeg add-on of the Media Kit on the host: the encoder with a buffer of
# 3 MiB in one call (test-media-encoder.cpp), and files that are saved and read
# back (test-media-file.cpp). It needs an FFmpeg for the host, version 6 or 8,
# with the encoders aac, ac3, flac, pcm_f32le, pcm_s16le, mjpeg, mpeg1video,
# mpeg2video and mpeg4. FFMPEG names the folder it is installed in; without it pkg-config
# finds the one of the computer. HAIKU names a Haiku tree, for Utilities.h.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
PLUGIN=src/add-ons/media/plugins/ffmpeg
R5=$ROOT/distro/media/$PLUGIN
HAIKU=${HAIKU:-$ROOT/haiku}
if [ -n "${FFMPEG:-}" ]; then
	export PKG_CONFIG_PATH="$FFMPEG/lib/pkgconfig" LD_LIBRARY_PATH="$FFMPEG/lib"
fi
include=$(pkg-config --variable=includedir libavcodec)
libs=$(pkg-config --libs libavformat libavfilter libavcodec libswscale libswresample libavutil)
dir=$(mktemp -d)
trap 'rm -rf "${dir:?}"' EXIT

# All headers of Haiku are the one of the test. They are made here, because
# String.h and string.h are one file on a Windows disk.
mkdir "$dir/kit"
for header in Application AutoDeleter Autolock Bitmap ByteOrder CodecTable Debug \
		DecoderPlugin DemuxerTable EncoderPlugin EncoderTable GraphicsDefs Locker MediaDefs \
		MediaFormats MediaIO OS ReaderPlugin Roster String WriterPlugin gfx_util; do
	echo '#include "MediaHostKit.h"' > "$dir/kit/$header.h"
done
cp "$HAIKU/$PLUGIN/Utilities.h" "$dir/kit/"

flags=(-I "$dir/kit" -I "$ROOT/scripts/media-host" -I "$R5" -isystem "$include")
for lib in avcodec avfilter avformat avutil swscale swresample; do
	flags+=(-isystem "$include/lib$lib")
done
build() {
	local test=$1
	shift
	# shellcheck disable=SC2086
	# the tests start a counter high and look at what is private
	g++ -std=c++17 -g -fno-access-control -Wall -Wno-multichar -Werror -D__STDC_CONSTANT_MACROS \
		-fsanitize=address,undefined "${flags[@]}" -o "$dir/$test" \
		"$ROOT/scripts/$test.cpp" "$@" $libs
}
build test-media-encoder "$R5/AVCodecEncoder.cpp"
build test-media-file "$R5"/AV{CodecDecoder,CodecEncoder,FormatWriter}.cpp
"$dir/test-media-encoder"
"$dir/test-media-file"
