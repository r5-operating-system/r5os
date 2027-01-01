#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Writes VideoCheckFilms.h of the FFmpeg add-on (make-video-check.cpp). Needed
# only when a format or a film changes, not for a build of R5.
#
# Needs an FFmpeg for this computer with libx264, libx265, libvpx and libaom, and
# its headers; FFMPEG names the folder it is installed in. The encoders only make
# the films; nothing of them goes in R5.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
PLUGIN=$ROOT/distro/media/src/add-ons/media/plugins/ffmpeg
if [ -n "${FFMPEG:-}" ]; then
	export PKG_CONFIG_PATH="$FFMPEG/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
	export LD_LIBRARY_PATH="$FFMPEG/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
fi
dir=$(mktemp -d)
trap 'rm -rf "${dir:?}"' EXIT

# what VideoCheck.h needs of Haiku
cat > "$dir/String.h" <<'EOF'
#include <stdint.h>
typedef uint8_t uint8;
typedef int32_t int32;
struct BString;
EOF
include=$(pkg-config --variable=includedir libavcodec)
# shellcheck disable=SC2046
g++ -std=c++17 -O1 -Wall -D__STDC_CONSTANT_MACROS -iquote "$PLUGIN" -iquote "$dir" -I "$dir" \
	-idirafter "$include" -idirafter "$include/libavcodec" -idirafter "$include/libavutil" \
	-o "$dir/make" "$ROOT/scripts/make-video-check.cpp" "$PLUGIN/VideoChecksum.cpp" \
	$(pkg-config --libs libavfilter libavcodec libavutil)
"$dir/make" > "$dir/films.h"
cp "$dir/films.h" "$PLUGIN/VideoCheckFilms.h"
