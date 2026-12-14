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
# Usage: make-laptop-stick.sh <archlinux-YYYY.MM.DD-x86_64.iso> <out.img>
set -eu
[ $# -eq 2 ] || { echo "usage: $0 <live.iso> <out.img>"; exit 1; }
ISO=$1
IMG=$2
HERE=$(cd "$(dirname "$0")" && pwd)
PKGS=$(mktemp -d)
trap 'rm -rf "$PKGS"' EXIT

python3 "$HERE/fetch-arch-pkgs.py" --iso "$ISO" --out "$PKGS" \
	bluez bluez-utils alsa-utils
# An empty directory is still copied, so the script finds pkgs-laptop/.
bash "$HERE/make-trace-stick.sh" "$ISO" "$IMG" \
	"laptop.sh=$HERE/capture-laptop.sh" \
	"laptop-tools.py=$HERE/laptop-tools.py" \
	"mask-capture.py=$HERE/mask-capture.py" \
	"pkgs-laptop=$PKGS"
