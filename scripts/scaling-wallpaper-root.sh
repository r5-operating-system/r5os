#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The part of scripts/scaling-wallpaper-guest.sh that needs root: the picture
# of the test screen in /tmp is app_server's, and only root can read it. The
# guest asks for one with a file want-NAME. The first picture written after
# that is copied to r5-screen-1-NAME.ppm, and the file goes away. It also
# keeps Tracker's last line about the wallpaper in "wallpaper".

out=/boot/home/users/user/mstests
picture=/tmp/r5-screen-1.ppm
while [ ! -e "$out/finished" ]; do
	for want in "$out"/want-*; do
		[ -e "$want" ] && [ "$picture" -nt "$want" ] || continue
		name=${want##*/want-}
		cp "$picture" "$out/copy.tmp" && chmod 644 "$out/copy.tmp" \
			&& mv "$out/copy.tmp" "$out/r5-screen-1-$name.ppm" \
			&& rm -f "$want"
	done
	if [ -d "$out" ]; then
		grep -a "Tracker: wallpaper:" /var/log/syslog | tail -n 1 \
			> "$out/wallpaper.tmp"
		chmod 644 "$out/wallpaper.tmp"
		mv "$out/wallpaper.tmp" "$out/wallpaper"
	fi
	sleep 2
done
