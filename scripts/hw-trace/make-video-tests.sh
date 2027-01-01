#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Makes the test videos for docs/design/VIDEO-DECODE.md, section 5: H.264
# 8 bit, H.265 8 and 10 bit and VP9 8 and 10 bit, each in 1920x1080 and
# 3840x2160, 120 pictures. The pictures come from FFmpeg's own test source, so
# no licence comes with them. Next to every video NAME stands NAME.framemd5:
# the checksum of each picture as the processor decodes it, in NV12 (8 bit) or
# P010 (10 bit), which is what a graphics card gives.
#
# Usage: make-video-tests.sh <directory>
#        make-video-tests.sh --check <directory>
# --check decodes every file again on one thread, VP9 also with a second
# decoder (libvpx), and compares each picture with NAME.framemd5.
#
# Needs an ffmpeg with libx264, libx265 and libvpx; FFMPEG names another one.
# The encoders are only used to make the files; nothing of them goes in R5.
set -eu
FFMPEG=${FFMPEG:-ffmpeg}
PICTURES=120
RATE=30

pictures_of() {
	# The checksum of each picture: the last field of a line without "#".
	sed -n '/^[^#]/s/.*, *//p' "$1"
}

layout_of() {
	case $1 in *-10bit-*) echo p010le ;; *) echo nv12 ;; esac
}

# checksums <video> <out> [ffmpeg input options]
checksums() {
	local file=$1 out=$2
	shift 2
	"$FFMPEG" -nostdin -v error -y "$@" -i "$file" -an \
		-pix_fmt "$(layout_of "$file")" -f framemd5 "$out"
}

check() {
	local dir=$1 bad=0 seen=0 f out
	out=$(mktemp)
	(cd "$dir" && sha256sum --quiet -c SHA256SUMS) || bad=1
	for f in "$dir"/*.mp4 "$dir"/*.webm; do
		seen=$((seen + 1))
		if [ "$(pictures_of "$f.framemd5" | wc -l)" -ne $PICTURES ]; then
			echo "FAIL $(basename "$f"): not $PICTURES checksums"
			bad=1
			continue
		fi
		checksums "$f" "$out" -threads 1
		if [ "$(pictures_of "$out")" = "$(pictures_of "$f.framemd5")" ]; then
			echo "ok $(basename "$f"), one thread"
		else
			echo "FAIL $(basename "$f"): one thread gives other pictures"
			bad=1
		fi
		case $f in *.webm)
			checksums "$f" "$out" -c:v libvpx-vp9
			if [ "$(pictures_of "$out")" = "$(pictures_of "$f.framemd5")" ]; then
				echo "ok $(basename "$f"), libvpx"
			else
				echo "FAIL $(basename "$f"): libvpx gives other pictures"
				bad=1
			fi ;;
		esac
	done
	[ $seen -eq 10 ] || { echo "FAIL: $seen videos, expected 10"; bad=1; }
	rm -f "$out"
	[ $bad -eq 0 ] && echo "all videos are right"
	return $bad
}

if [ "${1:-}" = --check ] && [ $# -eq 2 ]; then
	check "$2"
	exit
fi
[ $# -eq 1 ] || { echo "usage: $0 [--check] <directory>"; exit 1; }
DIR=$1
mkdir -p "$DIR"
rm -f "$DIR"/SHA256SUMS

# make <name> <width x height> <pixel format> <encoder options...>
make() {
	local name=$1 size=$2 pixels=$3
	shift 3
	"$FFMPEG" -nostdin -v error -y \
		-f lavfi -i "testsrc2=size=$size:rate=$RATE,noise=alls=10:allf=t" \
		-frames:v $PICTURES -pix_fmt "$pixels" "$@" \
		-color_range tv -colorspace bt709 -color_primaries bt709 -color_trc bt709 \
		-map_metadata -1 -fflags +bitexact "$DIR/$name"
	checksums "$DIR/$name" "$DIR/$name.framemd5"
	echo "$name: $(stat -c %s "$DIR/$name") bytes," \
		"$(pictures_of "$DIR/$name.framemd5" | wc -l) pictures"
}

for size in 1920x1080 3840x2160; do
	h=${size#*x}p
	make "h264-8bit-$h.mp4" $size yuv420p -c:v libx264 -preset medium \
		-profile:v high -crf 24 -g 60 -bf 3 -movflags +faststart
	make "h265-8bit-$h.mp4" $size yuv420p -c:v libx265 -preset fast \
		-profile:v main -crf 26 -tag:v hvc1 -movflags +faststart \
		-x265-params log-level=error:keyint=60
	make "h265-10bit-$h.mp4" $size yuv420p10le -c:v libx265 -preset fast \
		-profile:v main10 -crf 26 -tag:v hvc1 -movflags +faststart \
		-x265-params log-level=error:keyint=60
	# Two passes are not needed; alt-ref pictures (that are decoded and never
	# shown) come with a lag.
	make "vp9-8bit-$h.webm" $size yuv420p -c:v libvpx-vp9 -profile:v 0 \
		-crf 34 -b:v 0 -g 60 -lag-in-frames 16 -auto-alt-ref 1 -row-mt 1 \
		-tile-columns 2 -deadline good -cpu-used 5
	make "vp9-10bit-$h.webm" $size yuv420p10le -c:v libvpx-vp9 -profile:v 2 \
		-crf 34 -b:v 0 -g 60 -lag-in-frames 16 -auto-alt-ref 1 -row-mt 1 \
		-tile-columns 2 -deadline good -cpu-used 5
done
"$FFMPEG" -version | head -1 > "$DIR/made-with.txt"
(cd "$DIR" && sha256sum *.mp4 *.webm *.framemd5 > SHA256SUMS)
echo "done: $DIR ($(du -sh "$DIR" | cut -f1))"
