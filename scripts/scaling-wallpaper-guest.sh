#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The wallpaper on a second screen with another scale, in QEMU
# (docs/design/SCALING.md, "The wallpaper on the other screens"). In WSL, on a
# private copy of the image:
#   scripts/scaling-wallpaper-check.py pattern /tmp/r5-pattern.png
#   R5_MS_GUEST=scripts/scaling-wallpaper-guest.sh R5_MS_DEADLINE=1200 \
#   R5_MS_TEST=1920x1080 R5_MS_FILE=/tmp/r5-pattern.png \
#   scripts/qemu-multiscreen.py IMAGE OUT
#   scripts/scaling-wallpaper-check.py check OUT
# The main screen stays at 100 %, the test screen goes to 150, 125 and back to
# 100 %. The pattern has the pixels of the test screen, so with Fill every one
# of them must be on that screen as it is in the file, at every scale.

out=/boot/home/users/user/mstests
mkdir -p "$out"
say() { echo "mstest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
page() {
	note "page $*"
	hey Settings "$@" >> "$out/notes.txt" 2>&1
}
# The test screen writes its picture once a minute: after 65 seconds it is one
# from after the change.
other_picture() {
	sleep 65
	cp /tmp/r5-screen-1.ppm "$out/r5-screen-1-$1.ppm" 2>> "$out/notes.txt"
}
scale() {
	page dscl of View display of Window 0 with "scale=float($1)"
	sleep 8
}

say start
n=0
while ! hey Deskbar get Name of Window 0 > /dev/null 2>&1 && [ $n -lt 90 ]; do
	sleep 2
	n=$((n + 1))
done
sleep 20
# a picture has a name with its type
cp /boot/home/users/user/mstest-file /boot/home/users/user/pattern.png

# the pattern on every screen, Fill
/boot/system/preferences/Settings --page wallpaper &
sleep 10
page _RRC of View wallpaper of Window 0 with \
	"refs=file(/boot/home/users/user/pattern.png)"
sleep 3
page r5wp of View wallpaper of Window 0 with "fit=int32(2)"
sleep 5
say shot main-100
other_picture 100

# the scale of the test screen only
/boot/system/preferences/Settings --page display &
sleep 10
page dscr of View display of Window 0 with "be:screen=int32(1)"
sleep 3
scale 1.5
say shot main-second-150
other_picture 150
scale 1.25
other_picture 125

# another picture and back, while the screen has another scale
page_wallpaper() {
	/boot/system/preferences/Settings --page wallpaper &
	sleep 8
}
page_wallpaper
page r5wp of View wallpaper of Window 0 with "fit=int32(1)"
sleep 5
page r5wp of View wallpaper of Window 0 with "fit=int32(2)"
sleep 5
other_picture 125-again

/boot/system/preferences/Settings --page display &
sleep 8
page dscr of View display of Window 0 with "be:screen=int32(1)"
sleep 3
scale 1.0
say shot main-100-again
other_picture 100-again

grep -a "wallpaper\|display scale\|multi_screen" /var/log/syslog \
	>> "$out/notes.txt" 2>&1
note "done"
sync
say done
