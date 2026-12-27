#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Builds the laptop capture stick (docs/design/AIROS-HW-CAPTURE.md): the
# Arch Linux live ISO plus an R5TRACE partition with capture-laptop.sh, its
# Python helpers and the offline packages it needs (bluez, bluez-utils,
# alsa-utils and what they depend on, when the ISO does not have them).
# Runs in WSL from a worktree; needs mtools and the network for the
# packages. Write the image with scripts/write-stick.py like every stick.
#
# Usage: make-laptop-stick.sh <archlinux-YYYY.MM.DD-x86_64.iso> <out.img> [videos]
#   videos is the directory of make-video-tests.sh. With it the stick also has
#   what the video step needs (docs/design/VIDEO-DECODE.md, section 5): the
#   test videos, FFmpeg, the Vulkan and VA-API drivers and strace.
set -eu
[ $# -eq 2 ] || [ $# -eq 3 ] \
	|| { echo "usage: $0 <live.iso> <out.img> [videos]"; exit 1; }
ISO=$1
IMG=$2
VIDEO=${3:-}
NAMES="bluez bluez-utils alsa-utils"
FILES=()
if [ -n "$VIDEO" ]; then
	(cd "$VIDEO" && sha256sum --quiet -c SHA256SUMS)
	NAMES="$NAMES ffmpeg mesa vulkan-radeon vulkan-intel vulkan-tools"
	NAMES="$NAMES libva-utils intel-media-driver strace"
	FILES=("video=$VIDEO")
	# The packages and the videos, and room for the recording.
	export FAT_MB=${FAT_MB:-3072}
fi
HERE=$(cd "$(dirname "$0")" && pwd)
PKGS=$(mktemp -d)
trap 'rm -rf "$PKGS"' EXIT

python3 "$HERE/fetch-arch-pkgs.py" --iso "$ISO" --out "$PKGS" $NAMES
# An empty directory is still copied, so the script finds pkgs-laptop/.
bash "$HERE/make-trace-stick.sh" "$ISO" "$IMG" \
	"laptop.sh=$HERE/capture-laptop.sh" \
	"laptop-tools.py=$HERE/laptop-tools.py" \
	"mask-capture.py=$HERE/mask-capture.py" \
	"pkgs-laptop=$PKGS" "${FILES[@]}"
