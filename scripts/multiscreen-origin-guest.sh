#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
#
# The main screen at (0, 0), in QEMU (docs/DISPLAY-CORE.md, "Extended
# desktop", "Client coordinates"). Run it with
#   R5_MS_GUEST=scripts/multiscreen-origin-guest.sh \
#   R5_MS_EXTRA="multi_screen_place R5-0000-1 -1280 0" R5_MS_DEADLINE=900 \
#   scripts/qemu-multiscreen.py IMAGE OUT
# so the test screen (1280x720, in memory) is LEFT of the main screen
# (1280x800) from the start. QEMU's screendump shows the main screen; the
# test screen's picture is /tmp/r5-screen-<id>.ppm, written once a minute,
# copied here as r5-screen-<id>-<label>.ppm. The guest asks the host for
# input on the serial port: "key alt+esc" (Alt is the Command key; with
# Escape it opens the active window's menu bar), "tap X Y" (the pointer to
# a pixel of the main screen), "rel DX DY" (relative mouse steps, to reach
# the left screen) and "click left|right".

out=/boot/home/users/user/mstests
mkdir -p "$out"
say() { echo "mstest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
# StyledEdit's document window: its window 0 can be the hidden Open panel.
document() {
	for i in 0 1 2 3; do
		if hey StyledEdit get Title of Window $i 2> /dev/null \
				| grep -q Untitled; then
			echo $i
			return
		fi
	done
	echo 0
}
# The test screen's next picture, kept under a name.
left_picture() {
	sleep 65
	for f in /tmp/r5-screen-*.ppm; do
		[ -f "$f" ] || continue
		cp "$f" "${out}/$(basename "$f" .ppm)-$1.ppm"
	done
}

say start
n=0
while ! hey Deskbar get Name of Window 0 > /dev/null 2>&1 && [ $n -lt 90 ]; do
	sleep 2
	n=$((n + 1))
done
sleep 15
# Nothing has moved the pointer yet (#4760). The Deskbar and the desktop
# icons are on the main screen.
say shot base
note "Deskbar window 0"
hey Deskbar get Frame of Window 0 >> "$out/notes.txt" 2>&1
note "Tracker window 0 (the desktop)"
hey Tracker get Frame of Window 0 >> "$out/notes.txt" 2>&1
left_picture base

# Where StyledEdit and a Tracker window open by themselves.
note "StyledEdit opens"
/boot/system/apps/StyledEdit &
sleep 6
doc=$(document)
note "StyledEdit document window $doc"
hey StyledEdit get Frame of Window $doc >> "$out/notes.txt" 2>&1
note "Tracker home opens"
open /boot/home
sleep 6
hey Tracker get Frame of Window home >> "$out/notes.txt" 2>&1
say shot opened

# A window menu on the main screen: StyledEdit's File menu, from the
# keyboard (Command+Escape).
hey StyledEdit set Frame of Window $doc to "BRect(300,150,900,450)" \
	>> "$out/notes.txt" 2>&1
hey StyledEdit set Active of Window $doc to true >> "$out/notes.txt" 2>&1
sleep 2
say key alt+esc
sleep 3
say shot menu-main
say key esc
sleep 2

# The same menu with the window on the left screen.
note "StyledEdit to the left screen"
hey StyledEdit set Frame of Window $doc to "BRect(-1000,150,-400,450)" \
	>> "$out/notes.txt" 2>&1
hey StyledEdit set Active of Window $doc to true >> "$out/notes.txt" 2>&1
sleep 2
hey StyledEdit get Frame of Window $doc >> "$out/notes.txt" 2>&1
say key alt+esc
sleep 3
say shot menu-left-main
left_picture menu-left
say key esc
sleep 2

# A Tracker context menu on the main screen, by the tablet.
hey Tracker set Frame of Window home to "BRect(500,200,1100,600)" \
	>> "$out/notes.txt" 2>&1
sleep 2
say tap 1040 560
say click right
sleep 3
say shot context-main
say key esc
sleep 2

# The same with the Tracker window over most of the left screen: from the
# main screen's left edge, relative steps to the left land inside it.
note "Tracker home to the left screen"
hey Tracker set Frame of Window home to "BRect(-1270,100,-10,600)" \
	>> "$out/notes.txt" 2>&1
sleep 2
hey Tracker get Frame of Window home >> "$out/notes.txt" 2>&1
say tap 5 400
say rel -400 0
say click right
sleep 3
say shot context-left-main
left_picture context-left
say key esc
sleep 2

# A window put on no screen goes to the main screen when shown.
note "StyledEdit hidden, moved off every screen, shown"
hey StyledEdit set Hidden of Window $doc to true >> "$out/notes.txt" 2>&1
hey StyledEdit set Frame of Window $doc to "BRect(-5000,-3000,-4400,-2700)" \
	>> "$out/notes.txt" 2>&1
hey StyledEdit set Hidden of Window $doc to false >> "$out/notes.txt" 2>&1
sleep 2
hey StyledEdit get Frame of Window $doc >> "$out/notes.txt" 2>&1
say shot rescued

grep -a "multi_screen\|R5Output\|mouse position\|screen bounds\|pointer" \
	/var/log/syslog >> "$out/notes.txt" 2>&1
ls -l "$out" >> "$out/notes.txt" 2>&1
note "done"
sync
say done
