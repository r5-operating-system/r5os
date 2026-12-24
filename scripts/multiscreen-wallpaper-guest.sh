#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
#
# The wallpaper on every screen, in QEMU (issue #4747; docs/SETTINGS.md,
# "Wallpaper"; docs/DISPLAY-CORE.md, "Wallpaper on every screen"). Run it
# with
#   R5_MS_GUEST=scripts/multiscreen-wallpaper-guest.sh R5_MS_DEADLINE=900 \
#   scripts/qemu-multiscreen.py IMAGE OUT
# and once more with R5_MS_EXTRA="multi_screen_place R5-0000-1 -1280 0" for
# the test screen LEFT of the main screen. QEMU's screendump shows the main
# screen; the test screen's picture is /tmp/r5-screen-<id>.ppm, written
# once a minute, copied here as r5-screen-<id>-<label>.ppm. The page is
# driven with hey: the messages its controls send (the Fit menu, the right
# click on a card), to the view named "wallpaper" of the Settings window.

out=/boot/home/users/user/mstests
mkdir -p "$out"
say() { echo "mstest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
# The test screen's next picture, kept under a name.
other_picture() {
	sleep 65
	for f in /tmp/r5-screen-*.ppm; do
		[ -f "$f" ] || continue
		cp "$f" "${out}/$(basename "$f" .ppm)-$1.ppm"
	done
}
page() {
	note "page $*"
	hey Settings "$@" >> "$out/notes.txt" 2>&1
}

say start
n=0
while ! hey Deskbar get Name of Window 0 > /dev/null 2>&1 && [ $n -lt 90 ]; do
	sleep 2
	n=$((n + 1))
done
sleep 20

# As the image starts: the R5 picture, Fill, for every screen.
note "Tracker window 0 (the desktop)"
hey Tracker get Frame of Window 0 >> "$out/notes.txt" 2>&1
say shot base
other_picture base

# Tracker starts while both screens are already on, and no screen changes
# after it (issue #5615): both must have the picture again, and the syslog
# has a new "Tracker: wallpaper:" line with both.
lines=$(grep -a -c "Tracker: wallpaper:.*; screen 1 " /var/log/syslog)
hey Tracker quit >> "$out/notes.txt" 2>&1
sleep 5
/boot/system/Tracker > /dev/null 2>&1 &
sleep 15
after=$(grep -a -c "Tracker: wallpaper:.*; screen 1 " /var/log/syslog)
if [ "$after" -gt "$lines" ]; then
	note "PASS Tracker names both screens after its own restart"
else
	note "FAIL no Tracker: wallpaper: line with screen 1 after its restart"
fi
say shot tracker-restart
other_picture tracker-restart

# The Wallpaper page.
/boot/system/preferences/Settings --page wallpaper &
sleep 10
say shot page

# Span (Fit menu, 'r5wp', fit 6).
page r5wp of View wallpaper of Window 0 with fit=int32\(6\)
sleep 6
say shot span
other_picture span

# Fill again, then Solid color on the second screen only (right click on
# the first card, "Set for screen …": 'r5sf', card 0, screen index 1).
page r5wp of View wallpaper of Window 0 with fit=int32\(2\)
sleep 3
page r5sf of View wallpaper of Window 0 with card=int32\(0\) \
	and target=int32\(1\)
sleep 6
say shot solid-second
other_picture solid-second

note "Desktop attribute"
listattr -l /boot/home/users/user/Desktop >> "$out/notes.txt" 2>&1
grep -a "wallpaper\|multi_screen\|bgndimg" /var/log/syslog \
	>> "$out/notes.txt" 2>&1
ls -l "$out" >> "$out/notes.txt" 2>&1
note "done"
sync
say done
