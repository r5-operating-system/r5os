#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Makes the two films of ten minutes that play-test on the test stick plays
# (step V2 of docs/design/VIDEO-DECODE.md): H.264, and H.265 with 10 bits, both
# 1920x1080 with a very soft tone. FFmpeg's own test source makes the pictures
# and the tone, so no licence comes with them.
#
# Usage: make-play-films.sh <directory>
# Needs an ffmpeg with libx264 and libx265; FFMPEG names another one.
set -eu
[ $# -eq 1 ] || { echo "usage: $0 <directory>"; exit 1; }
FFMPEG=${FFMPEG:-ffmpeg}
mkdir -p "$1"

film() {
	local name=$1
	shift
	"$FFMPEG" -nostdin -v error -y \
		-f lavfi -i testsrc2=size=1920x1080:rate=30 \
		-f lavfi -i sine=frequency=330:sample_rate=48000 -t "${SECONDS_LONG:-600}" \
		"$@" -b:v 900k -g 150 -af volume=0.02 -c:a aac -b:a 64k "$name"
}

film "$1/play-h264-1080p.mp4" -c:v libx264 -preset veryfast -pix_fmt yuv420p \
	-maxrate 2M -bufsize 4M -bf 2 &
first=$!
film "$1/play-h265-10bit-1080p.mp4" -c:v libx265 -preset ultrafast \
	-x265-params log-level=error -pix_fmt yuv420p10le -tag:v hvc1 &
wait $first
wait $!
