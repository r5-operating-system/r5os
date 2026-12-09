#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
#
# The extended desktop in QEMU, the guest side (docs/DISPLAY-CORE.md,
# "Extended desktop"). scripts/qemu-multiscreen.py plants this as
# /boot/home/users/user/mstest and starts it from the UserBootscript. QEMU has one
# display, so the second screen is app_server's test screen in memory
# (multi_screen_test_output), which writes /tmp/r5-screen-<id>.ppm. This
# script puts a window across the seam, opens the Display page, and says
# on the serial port when the host should take a screendump:
# "shot NAME".

out=/boot/home/users/user/mstests
mkdir -p "$out"
say() { echo "mstest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }

say start
note "start, hey: $(command -v hey)"
# The desktop and the Deskbar first.
n=0
while ! hey Deskbar get Name of Window 0 > /dev/null 2>&1 && [ $n -lt 90 ]; do
	sleep 2
	n=$((n + 1))
done
sleep 15
say shot base
# Where the Deskbar and Tracker's windows (the desktop first) are.
for i in 0 1; do
	note "Deskbar window $i"
	hey Deskbar get Frame of Window $i >> "$out/notes.txt" 2>&1
done
for i in 0 1 2; do
	note "Tracker window $i"
	hey Tracker get Title of Window $i >> "$out/notes.txt" 2>&1
	hey Tracker get Frame of Window $i >> "$out/notes.txt" 2>&1
done

# A window that starts on the main screen and reaches onto the second.
note "StyledEdit"
/boot/system/apps/StyledEdit &
sleep 6
hey StyledEdit set Frame of Window 0 to "BRect(700,150,1400,450)" \
	>> "$out/notes.txt" 2>&1
sleep 3
hey StyledEdit get Frame of Window 0 >> "$out/notes.txt" 2>&1
say shot straddle

# Fully on the second screen.
hey StyledEdit set Frame of Window 0 to "BRect(1200,150,1700,450)" \
	>> "$out/notes.txt" 2>&1
sleep 3
hey StyledEdit get Frame of Window 0 >> "$out/notes.txt" 2>&1
say shot second

# The Display page shows both screens.
note "Settings --page display"
/boot/system/preferences/Settings --page display &
sleep 10
say shot display

# The test screen writes its picture every minute after the first one;
# then it shows the window on the second screen and the Display page.
sleep 70
ls -l /tmp/ >> "$out/notes.txt" 2>&1
cp /tmp/r5-screen-*.ppm "$out/" >> "$out/notes.txt" 2>&1
grep -a "multi_screen\|R5Output\|display core" /var/log/syslog \
	>> "$out/notes.txt" 2>&1
note "done"
sync
say done
