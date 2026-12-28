#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# The Media Kit's encoder on the host, with a buffer of 3 MiB in one call
# (test-media-encoder.cpp). It needs an FFmpeg for the host, version 6 or 8,
# with the encoders aac, ac3, flac and pcm_f32le. FFMPEG names the folder it
# is installed in; without it pkg-config finds the one of the computer.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
PLUGIN=$ROOT/distro/media/src/add-ons/media/plugins/ffmpeg
if [ -n "${FFMPEG:-}" ]; then
	export PKG_CONFIG_PATH="$FFMPEG/lib/pkgconfig" LD_LIBRARY_PATH="$FFMPEG/lib"
fi
include=$(pkg-config --variable=includedir libavcodec)
libs=$(pkg-config --libs libavcodec libswscale libswresample libavutil)
dir=$(mktemp -d)
trap 'rm -rf "${dir:?}"' EXIT

flags=(-I "$ROOT/scripts/media-host" -I "$PLUGIN" -isystem "$include")
for lib in avcodec avutil swscale swresample; do
	flags+=(-isystem "$include/lib$lib")
done
# shellcheck disable=SC2086
g++ -std=c++17 -g -Wall -Werror -D__STDC_CONSTANT_MACROS -fsanitize=address,undefined \
	"${flags[@]}" -o "$dir/test" "$ROOT/scripts/test-media-encoder.cpp" \
	"$PLUGIN/AVCodecEncoder.cpp" $libs
"$dir/test"
