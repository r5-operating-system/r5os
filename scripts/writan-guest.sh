#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
# Planted as /boot/home/users/user/writantest. The host watches /dev/dprintf for "writan:".
mkdir /tmp/writantest.lock 2>/dev/null || exit 0
echo "writan: start" > /dev/dprintf
sleep 2
screenmode 1280 800 32 >/dev/null 2>&1
echo "writan: screenmode $?" > /dev/dprintf

chmod 755 /boot/home/users/user/WritanHostileTest 2>/dev/null
ls -l /boot/home/users/user/WritanHostileTest /boot/home/users/user/hostile > /dev/dprintf 2>&1
echo "writan: hostile-test" > /dev/dprintf
/boot/home/users/user/WritanHostileTest /boot/home/users/user/hostile > /dev/dprintf 2>&1
echo "writan: test-exit $?" > /dev/dprintf

# One window at a time, so a click lands on the document and not on
# the one behind it.
hey application/x-vnd.R5-Writan QUIT >/dev/null 2>&1
sleep 1
/boot/system/apps/Writan /boot/home/users/user/hostile/cells.r5doc &
sleep 5
echo "writan: drag 250 250 520 250" > /dev/dprintf
sleep 2
echo "writan: shot cells-selected" > /dev/dprintf
sleep 1
# The Table menu, after File, Edit, View, Insert, Format and Layout.
echo "writan: click 381 48" > /dev/dprintf
sleep 1
echo "writan: shot cells-menu" > /dev/dprintf
sleep 1
# Press and release on the words Merge cells.
echo "writan: drag 406 312 406 318" > /dev/dprintf
sleep 2
echo "writan: shot cells-merged" > /dev/dprintf
sleep 1

hey application/x-vnd.R5-Writan QUIT >/dev/null 2>&1
sleep 1
/boot/system/apps/Writan /boot/home/users/user/hostile/table-start.r5doc &
sleep 5
echo "writan: key alt+a" > /dev/dprintf
sleep 2
echo "writan: key delete" > /dev/dprintf
sleep 2
echo "writan: shot table-delete" > /dev/dprintf
sleep 1

hey application/x-vnd.R5-Writan QUIT >/dev/null 2>&1
sleep 1
/boot/system/apps/Writan /boot/home/users/user/hostile/sections.r5doc &
sleep 5
# Select all is the command key, which is Alt on this keyboard.
echo "writan: key alt+a" > /dev/dprintf
sleep 2
echo "writan: key delete" > /dev/dprintf
sleep 2
echo "writan: shot after-delete" > /dev/dprintf
sleep 2

hey application/x-vnd.R5-Writan QUIT >/dev/null 2>&1
sleep 1
/boot/system/apps/Writan /boot/home/users/user/hostile/filelink.r5doc &
sleep 4
echo "writan: shot two-windows" > /dev/dprintf
sleep 2
echo "writan: click 260 190 alt" > /dev/dprintf
sleep 2
echo "writan: shot link-alert" > /dev/dprintf
sleep 2
echo "writan: key esc" > /dev/dprintf
sleep 1

for name in equation equation-matrix; do
	hey application/x-vnd.R5-Writan QUIT >/dev/null 2>&1
	sleep 1
	/boot/system/apps/Writan /boot/home/users/user/hostile/$name.docx &
	# On a busy host the first window takes more than 5 s to draw.
	sleep 12
	echo "writan: shot $name" > /dev/dprintf
	sleep 2
done

# Round 8: a new document, Insert, Equation (the seventh item), then
# a/b, x^2 and \alpha, each built up on Space.
hey application/x-vnd.R5-Writan QUIT >/dev/null 2>&1
sleep 1
/boot/system/apps/Writan &
# A new window takes longer to draw the first time.
sleep 12
# The first click only makes the new window active.
echo "writan: click 500 400" > /dev/dprintf
sleep 1
echo "writan: click 221 48" > /dev/dprintf
sleep 2
echo "writan: shot insert-menu" > /dev/dprintf
sleep 1
# Close the menu and send Insert > Equation to the window itself, so the
# step does not hang on where the menu item is.
echo "writan: key esc" > /dev/dprintf
sleep 1
hey application/x-vnd.R5-Writan 'qieq' Window 0 > /dev/dprintf 2>&1
sleep 5
echo "writan: shot equation-insert" > /dev/dprintf
sleep 1
echo "writan: key a" > /dev/dprintf
sleep 0.3
echo "writan: key slash" > /dev/dprintf
sleep 0.3
echo "writan: key b" > /dev/dprintf
sleep 0.3
echo "writan: key spc" > /dev/dprintf
sleep 0.3
echo "writan: key spc" > /dev/dprintf
sleep 0.3
echo "writan: key x" > /dev/dprintf
sleep 0.3
echo "writan: key shift+6" > /dev/dprintf
sleep 0.3
echo "writan: key 2" > /dev/dprintf
sleep 0.3
echo "writan: key spc" > /dev/dprintf
sleep 0.3
echo "writan: key spc" > /dev/dprintf
sleep 0.3
echo "writan: key backslash" > /dev/dprintf
sleep 0.3
echo "writan: key a" > /dev/dprintf
sleep 0.3
echo "writan: key l" > /dev/dprintf
sleep 0.3
echo "writan: key p" > /dev/dprintf
sleep 0.3
echo "writan: key h" > /dev/dprintf
sleep 0.3
echo "writan: key a" > /dev/dprintf
sleep 0.3
echo "writan: key spc" > /dev/dprintf
sleep 0.3
sleep 5
echo "writan: shot equation-typed" > /dev/dprintf
sleep 2
# Escape leaves the equation; on a new line Option-Command-= starts a
# second one, and y^3 goes into it. The side panel changes tab on each
# step; on a busy host that takes seconds.
echo "writan: key esc" > /dev/dprintf
sleep 3
echo "writan: key ret" > /dev/dprintf
sleep 2
echo "writan: key meta_l+alt+equal" > /dev/dprintf
sleep 4
echo "writan: key y" > /dev/dprintf
sleep 0.3
echo "writan: key shift+6" > /dev/dprintf
sleep 0.3
echo "writan: key 3" > /dev/dprintf
sleep 0.3
echo "writan: key spc" > /dev/dprintf
sleep 8
echo "writan: shot equation-shortcut" > /dev/dprintf
sleep 2

if [ -f /boot/home/users/user/hostile/word.docx ]; then
	hey application/x-vnd.R5-Writan QUIT >/dev/null 2>&1
	sleep 1
	/boot/system/apps/Writan /boot/home/users/user/hostile/word.docx &
	sleep 4
	echo "writan: shot word" > /dev/dprintf
	sleep 2
fi

echo "writan: done" > /dev/dprintf
