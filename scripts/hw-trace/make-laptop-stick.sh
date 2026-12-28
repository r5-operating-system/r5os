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
#   test videos, FFmpeg, the Vulkan and VA-API drivers and strace. The stick
#   then starts that recording by itself (stick-start.sh); the start menu also
#   has the two recordings of docs/design/SLEEP-LINUX-CAPTURE.md.
#   PKGS=<directory> takes packages that were fetched before for this ISO.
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
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

if [ -z "${PKGS:-}" ]; then
	PKGS=$work/pkgs
	mkdir "$PKGS"
	python3 "$HERE/fetch-arch-pkgs.py" --iso "$ISO" --out "$PKGS" $NAMES
fi
# FAT does not take the ":" of an epoch ("mesa-1:26.3.1"). pacman reads the name
# and the version from inside the package.
mkdir "$work/stick-pkgs"
for f in "$PKGS"/*; do
	[ -e "$f" ] || continue
	name=$(basename "$f")
	cp "$f" "$work/stick-pkgs/${name//:/_}"
done
# An empty directory is still copied, so the script finds pkgs-laptop/.
bash "$HERE/make-trace-stick.sh" "$ISO" "$IMG" \
	"start.sh=$HERE/stick-start.sh" \
	"laptop.sh=$HERE/capture-laptop.sh" \
	"laptop-tools.py=$HERE/laptop-tools.py" \
	"mask-capture.py=$HERE/mask-capture.py" \
	"pkgs-laptop=$work/stick-pkgs" "${FILES[@]}"
[ -n "$VIDEO" ] || exit 0

# The start menu, in the EFI partition of the ISO (type EFh). Each entry is the
# ISO's own first entry with a longer kernel line, so the rest of it stays right.
start=$(sfdisk -d "$IMG" | sed -n 's/.*start= *\([0-9]*\),.*type=ef.*/\1/p')
[ -n "$start" ] || { echo "no EFI partition in $IMG"; exit 1; }
ESP=$IMG@@$((start * 512))
ENTRIES=::/loader/entries
mcopy -i "$ESP" "$ENTRIES/01-archiso-linux.conf" "$work/arch.conf"
COMMON="copytoram log_buf_len=16M systemd.mount-extra=LABEL=R5TRACE:/mnt:vfat"
COMMON="$COMMON script=/mnt/start.sh"

# entry <number> <title> <words> [kernel options]
entry() {
	sed -e "s|^title .*|title    $2|" -e "s|^sort-key .*|sort-key 00-$1|" \
		-e "s|^options .*|& $COMMON r5words=$3 ${4:-}|" "$work/arch.conf" \
		> "$work/00-r5-$1.conf"
	[ "$(grep -c "r5words=$3\|^title    $2\|^sort-key 00-$1" "$work/00-r5-$1.conf")" -eq 3 ] \
		|| { echo "the ISO's start menu entry looks different"; exit 1; }
	mcopy -o -i "$ESP" "$work/00-r5-$1.conf" "$ENTRIES/"
}
NOGPU=modprobe.blacklist=amdgpu,i915
entry 1 "R5: record video (starts by itself)" only,video $NOGPU
entry 2 "R5: record sleep, registers" only,gpu $NOGPU
entry 3 "R5: record sleep, with lid and buttons" only,sleep,long
printf 'timeout 10\ndefault 00-r5-1.conf\n' > "$work/loader.conf"
mcopy -o -i "$ESP" "$work/loader.conf" ::/loader/loader.conf
mdir -b -i "$ESP" "$ENTRIES"
