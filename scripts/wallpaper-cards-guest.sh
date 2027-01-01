#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The Wallpaper page's picture cards in QEMU (#4996), the guest side. Plant
# it in the home folder and start it from the UserBootscript, like
# scripts/tracker-extensions-guest.sh. It says on the serial port what is on
# screen ("trtest: shot NAME"); the host takes the screendump then. Run it on
# the image before and after the change and compare the two shots: the cards
# must look the same.

say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
shot() { sleep 3; say "shot $1"; sleep 4; }

say "start $(date +%T)"
sleep 25

# The page id is WallpaperModule::Identifier().
/boot/system/preferences/Settings --page wallpaper > /dev/null 2>&1 &
sleep 8
shot wallpaper

say "done"
