#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The case that always loses its window: Settings, Sound page, Output tab
# (and App volume as the control). For each: a QEMU screendump, the VGA
# card's memory (aomi: vram) and an in-guest /bin/screenshot, which reads
# app_server's own front buffer mapping (DrawingEngine::ReadBitmap()).
# Run it twice, once as is and once with
#   AOMI_KERNEL_LINES="amd64_large_pages false"
# Run: AOMI_GUEST=scripts/window-fade-sound-guest.sh \
#      scripts/qemu-aomi.py <image> <out-dir>
say() { echo "aomi: $1" > /dev/dprintf; }
# every picture asked for so far is taken when this returns (qemu-aomi.py)
sync_host() { say sync; sleep 1; }
note() { echo "wfs: $1" > /dev/dprintf; }
LOG=/boot/system/var/log/syslog
DIR=/boot/home/users/user/wfs
mkdir -p $DIR
three() {
	# the card before the in-guest screenshot, the screenshot (it locks
	# the screen and calls FrontBuffer(), which drains the compositor), and
	# the card again after it: a window that shows up only in the second
	# vram picture was released by that read, not by its own drawing
	say "shot wfs-$1"
	say "vram wfs-$1-vram"
	sync_host
	sleep 3
	timeout 30 /bin/screenshot -s $DIR/wfs-$1.png > /dev/null 2>&1
	note "$1 in-guest screenshot written $(test -f $DIR/wfs-$1.png && echo yes)"
	sleep 3
	say "vram wfs-$1-vram-after"
	sleep 1
}
say start
sleep 20
note "large pages: $(grep -a -c 'amd64_large_pages enabled' $LOG) enabled lines; vesa: $(grep -a 'area \"vesa frame buffer\"' $LOG | tail -1)"
n=0
for tab in output apps output; do
	n=$((n + 1))
	/boot/system/preferences/Settings --page sound --tab $tab > /dev/null 2>&1 &
	sleep 8
	three "$n-$tab"
	note "$tab hey Frame = $(hey Settings get Frame of Window 0 2>&1 | tr '\n' ' ' | cut -c1-120)"
	sync_host
	hey Settings quit > /dev/null 2>&1
	sleep 4
done
say done
