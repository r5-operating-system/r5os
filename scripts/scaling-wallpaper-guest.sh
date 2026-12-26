#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The wallpaper on a second screen with another scale, in QEMU
# (docs/design/SCALING.md, "The wallpaper on the other screens"). In WSL, on a
# private copy of the image, once with SIZE 1920x1080 and once with 2560x1440:
#   scripts/scaling-wallpaper-check.py pattern /tmp/r5-pattern.png SIZE
#   R5_MS_GUEST=scripts/scaling-wallpaper-guest.sh \
#   R5_MS_ROOT=scripts/scaling-wallpaper-root.sh R5_MS_DEADLINE=1500 \
#   R5_MS_TEST=SIZE R5_MS_FILE=/tmp/r5-pattern.png \
#   scripts/qemu-multiscreen.py IMAGE OUT && \
#   scripts/scaling-wallpaper-check.py check OUT
# The main screen stays at 100 %, the test screen goes to 150, 125 and back to
# 100 %. The pattern has the pixels of the test screen, so with Fill every one
# of them must be on that screen as it is in the file, at every scale. When a
# step had no effect the guest says "fail" and the first script ends with 1.

out=/boot/home/users/user/mstests
mkdir -p "$out"
say() { echo "mstest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
fail() {
	note "FAIL $*"
	say "fail $*"
}
finish() {
	grep -a "wallpaper\|display scale\|multi_screen" /var/log/syslog \
		>> "$out/notes.txt" 2>&1
	note "done"
	touch "$out/finished"
	sync
	say done
	exit
}
page() {
	note "page $*"
	hey Settings "$@" >> "$out/notes.txt" 2>&1
}
open_page() {
	/boot/system/preferences/Settings --page "$1" &
	sleep 10
}
# The test screen writes its picture once a minute; the root script copies the
# next one.
other_picture() {
	touch "$out/want-$1"
	n=0
	while [ -e "$out/want-$1" ] && [ $n -lt 90 ]; do
		sleep 2
		n=$((n + 1))
	done
	[ -s "$out/r5-screen-1-$1.ppm" ] || fail "no picture of the screen: $1"
}
# What Tracker says it did last: "screen 1 (key) 1707x960 at 1920,0: picture
# 2560x1440, fit 2".
second_screen() {
	sed -n 's/.*; screen 1 ([^)]*) //p' "$out/wallpaper"
}
# The test screen in units must be as large as that scale makes it.
scale() {
	page dscl of View display of Window 0 with "scale=float($1)"
	sleep 8
	units="$(((width * 100 + $2 - 1) / $2))x$(((height * 100 + $2 - 1) / $2))"
	case "$(second_screen)" in
		"$units at "*) ;;
		*) fail "no $2 %: $(second_screen), not $units" ;;
	esac
}
fit() {
	page r5wp of View wallpaper of Window 0 with "fit=int32($1)"
	sleep 5
	case "$(second_screen)" in
		*", fit $1") ;;
		*) fail "no fit $1: $(second_screen)" ;;
	esac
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
size=$(second_screen | sed 's/ at .*//')
width=${size%x*}
height=${size#*x}

# The pattern on every screen, Fill. hey sends _RRC ("load") without its
# specifiers, so it is sent to the page itself (let ... do).
open_page wallpaper
page let View wallpaper of Window 0 do load \
	"file(/boot/home/users/user/pattern.png)"
sleep 3
fit 2
case "$(second_screen)" in
	"$size at "*": picture $size, fit 2") ;;
	*)
		fail "the pattern is not on the second screen: $(second_screen)"
		say shot no-pattern
		finish
		;;
esac
say shot main-100
other_picture 100

# the scale of the test screen only
open_page display
page dscr of View display of Window 0 with "be:screen=int32(1)"
sleep 3
scale 1.5 150
say shot main-second-150
other_picture 150
scale 1.25 125
other_picture 125

# another fit and back, while the screen has another scale
open_page wallpaper
fit 1
fit 2
other_picture 125-again

open_page display
page dscr of View display of Window 0 with "be:screen=int32(1)"
sleep 3
scale 1.0 100
say shot main-100-again
other_picture 100-again
finish
