#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
# Planted as /boot/home/quilltest. The host watches /dev/dprintf for "quill:".
mkdir /tmp/quilltest.lock 2>/dev/null || exit 0
echo "quill: start" > /dev/dprintf
sleep 2
screenmode 1280 800 32 >/dev/null 2>&1

chmod 755 /boot/home/QuillHostileTest 2>/dev/null
ls -l /boot/home/QuillHostileTest /boot/home/hostile > /dev/dprintf 2>&1
/boot/home/QuillHostileTest /boot/home/hostile > /dev/dprintf 2>&1
echo "quill: test-exit $?" > /dev/dprintf

# One window at a time, so a click lands on the document and not on
# the one behind it.
hey application/x-vnd.R5-Quill QUIT >/dev/null 2>&1
sleep 1
/boot/system/apps/Quill /boot/home/hostile/cells.r5doc &
sleep 5
echo "quill: drag 250 250 520 250" > /dev/dprintf
sleep 2
echo "quill: shot cells-selected" > /dev/dprintf
sleep 1
echo "quill: click 310 48" > /dev/dprintf
sleep 1
echo "quill: shot cells-menu" > /dev/dprintf
sleep 1
# Press and release on the words Merge cells.
echo "quill: drag 356 330 356 343" > /dev/dprintf
sleep 2
echo "quill: shot cells-merged" > /dev/dprintf
sleep 1

hey application/x-vnd.R5-Quill QUIT >/dev/null 2>&1
sleep 1
/boot/system/apps/Quill /boot/home/hostile/table-start.r5doc &
sleep 5
echo "quill: key alt+a" > /dev/dprintf
sleep 2
echo "quill: key delete" > /dev/dprintf
sleep 2
echo "quill: shot table-delete" > /dev/dprintf
sleep 1

hey application/x-vnd.R5-Quill QUIT >/dev/null 2>&1
sleep 1
/boot/system/apps/Quill /boot/home/hostile/sections.r5doc &
sleep 5
# Select all is the command key, which is Alt on this keyboard.
echo "quill: key alt+a" > /dev/dprintf
sleep 2
echo "quill: key delete" > /dev/dprintf
sleep 2
echo "quill: shot after-delete" > /dev/dprintf
sleep 2

hey application/x-vnd.R5-Quill QUIT >/dev/null 2>&1
sleep 1
/boot/system/apps/Quill /boot/home/hostile/filelink.r5doc &
sleep 4
echo "quill: shot two-windows" > /dev/dprintf
sleep 2
echo "quill: click 260 190 alt" > /dev/dprintf
sleep 2
echo "quill: shot link-alert" > /dev/dprintf
sleep 2
echo "quill: key esc" > /dev/dprintf
sleep 1

if [ -f /boot/home/hostile/word.docx ]; then
	hey application/x-vnd.R5-Quill QUIT >/dev/null 2>&1
	sleep 1
	/boot/system/apps/Quill /boot/home/hostile/word.docx &
	sleep 4
	echo "quill: shot word" > /dev/dprintf
	sleep 2
fi

echo "quill: done" > /dev/dprintf
