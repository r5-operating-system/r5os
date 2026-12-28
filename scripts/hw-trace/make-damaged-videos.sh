#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Makes the damaged test videos for step A5 of docs/design/VIDEO-DECODE.md from
# the 1080p videos of make-video-tests.sh. A player must not crash or hang on
# them, on the processor and on the graphics card. After the damage the
# pictures may differ between decoders, so there are no checksums to compare.
#
#   NAME-cut          the file ends in the middle
#   NAME-bits         wrong bytes in packets 40 to 49
#   NAME-lost         packets 40 to 49 are missing
#   NAME-nokey        the first key frame is missing
#   NAME-size         the picture size changes halfway
#
# Usage: make-damaged-videos.sh <directory of make-video-tests.sh> <out>
# Needs the ffmpeg of make-video-tests.sh; FFMPEG names another one.
set -eu
FFMPEG=${FFMPEG:-ffmpeg}
[ $# -eq 2 ] || { echo "usage: $0 <videos> <out>"; exit 1; }
FROM=$1
OUT=$2
mkdir -p "$OUT"
rm -f "$OUT/SHA256SUMS"
work=$(mktemp -d)
trap 'rm -rf "${work:?}"' EXIT

run() {
	"$FFMPEG" -nostdin -v error -y -fflags +bitexact "$@"
}

# show <file>: how many pictures the processor gets out of it. Errors are
# expected; a crash or a decoder that never stops is not.
show() {
	local code=0
	timeout 60 "$FFMPEG" -nostdin -v quiet -threads 1 -i "$1" -an \
		-f framemd5 "$work/md5" -y || code=$?
	[ $code -lt 124 ] || { echo "FAIL $1: exit $code"; exit 1; }
	echo "$(basename "$1"): $(stat -c %s "$1") bytes," \
		"$(grep -vc '^#' "$work/md5" || true) of 120 pictures"
}

damage() {
	local file=$1 in=$FROM/$1 name=${1%.*} ext=${1##*.} to
	local tmp=$work/$name
	mkdir "$tmp"
	[ -f "$in" ] || { echo "no $in: run make-video-tests.sh first"; exit 1; }

	# The index of an MP4 stands at the front (+faststart), so a file that
	# ends early still opens.
	head -c $(($(stat -c %s "$in") * 6 / 10)) "$in" > "$OUT/$name-cut.$ext"
	run -i "$in" -c copy -bsf:v "noise=amount=if(between(n\\,40\\,49)\\,500\\,0)" \
		"$OUT/$name-bits.$ext"
	run -i "$in" -c copy -bsf:v "noise=drop=between(n\\,40\\,49)" \
		"$OUT/$name-lost.$ext"
	run -i "$in" -c copy -bsf:v "noise=drop=eq(n\\,0)" "$OUT/$name-nokey.$ext"

	# The second half is 1280x720, in the same track: H.264 and H.265 as a
	# broadcast stream, VP9 in one WebM.
	case $name in
		h264-*) set -- -c:v libx264 -crf 24 -g 60; to=ts ;;
		h265-*) set -- -c:v libx265 -crf 26 -x265-params \
			log-level=error:keyint=60; to=ts ;;
		vp9-*) set -- -c:v libvpx-vp9 -crf 34 -b:v 0 -g 60 -row-mt 1 \
			-deadline realtime -cpu-used 8; to=ivf ;;
	esac
	run -i "$in" -frames:v 60 "$@" "$tmp/a.$to"
	run -ss 2 -i "$in" -frames:v 60 -vf scale=1280:720 "$@" \
		-output_ts_offset 2 "$tmp/b.$to"
	if [ $to = ts ]; then
		cat "$tmp/a.ts" "$tmp/b.ts" > "$OUT/$name-size.ts"
	else
		printf "file '%s'\n" "$tmp/a.ivf" "$tmp/b.ivf" > "$tmp/list"
		run -f concat -safe 0 -i "$tmp/list" -c copy "$OUT/$name-size.webm"
	fi
}

# One process per video; "wait" gives each one's exit code.
jobs=()
for file in h264-8bit-1080p.mp4 h265-8bit-1080p.mp4 h265-10bit-1080p.mp4 \
	vp9-8bit-1080p.webm vp9-10bit-1080p.webm; do
	damage "$file" &
	jobs+=($!)
done
for job in "${jobs[@]}"; do
	wait "$job"
done
count=0
for file in "$OUT"/*.mp4 "$OUT"/*.webm "$OUT"/*.ts; do
	show "$file"
	count=$((count + 1))
done
(cd "$OUT" && sha256sum *.mp4 *.webm *.ts > SHA256SUMS)
[ $count -eq 25 ] || { echo "FAIL: $count videos, expected 25"; exit 1; }
echo "done: $OUT ($count videos)"
