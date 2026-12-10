#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
# Planted as /boot/home/users/user/writantest by writan-roundtrip-qemu.py with
# R5_WRITAN_GUEST set to this file: the second run for the code review
# fixes of 4 Dec 2026. WritanHostileTest; the RTF emoji sample; the link
# cursor with Command; input method events (WritanGuestTool ime); dragging
# the selection; a drag of text and of a picture from another program
# (WritanGuestTool source); auto-scroll. The host watches /dev/dprintf for
# "writan:", takes the screenshots, presses the keys and moves the mouse.
mkdir /tmp/writantest.lock 2>/dev/null || exit 0
echo "writan: start" > /dev/dprintf
sleep 45
screenmode 1280 800 32 >/dev/null 2>&1
RT=/boot/home/users/user/rt
HOSTILE=/boot/home/users/user/hostile
WRITAN=application/x-vnd.R5-Writan
TOOL=/boot/home/users/user/WritanGuestTool
chmod 755 /boot/home/users/user/WritanHostileTest $TOOL 2>/dev/null

say() {
	echo "writan: $*" > /dev/dprintf
}

/boot/home/users/user/WritanHostileTest $HOSTILE > /dev/dprintf 2>&1
say test-exit $?

quit_writan() {
	hey $WRITAN QUIT >/dev/null 2>&1
	sleep 2
}

# RTF: a \u pair is one emoji; lone halves are dropped.
quit_writan
/boot/system/apps/Writan $HOSTILE/surrogates.rtf &
sleep 10
say shot rtf-emoji
sleep 2
quit_writan

# The link cursor: an I-beam over a link, a hand with Command (Alt here).
/boot/system/apps/Writan $RT/link.docx &
sleep 10
say move 500 500
sleep 1
say move 230 276
sleep 2
say shot link-plain
sleep 1
say keydown alt
sleep 1
say move 233 277
sleep 2
say shot link-command
sleep 1
say keyup alt
sleep 1
quit_writan

# Input methods, then dragging the selection, on one document that is
# not closed again (it has changes).
/boot/system/apps/Writan $RT/normal.docx &
sleep 10
say click 420 230
sleep 1
say key end
sleep 1
$TOOL ime normal.docx start > /dev/dprintf 2>&1
sleep 1
$TOOL ime normal.docx change imeword > /dev/dprintf 2>&1
sleep 2
say shot ime-composing
sleep 1
$TOOL ime normal.docx confirm imeword > /dev/dprintf 2>&1
sleep 1
$TOOL ime normal.docx stop > /dev/dprintf 2>&1
sleep 2
say shot ime-confirmed
sleep 1

say key shift+home
sleep 2
say shot drag-selected
sleep 1
say slowdrag 230 300 262 597
sleep 3
say shot drag-moved
sleep 1
# With Control the moved words (still selected) are copied to "Tab:".
say keydown ctrl
sleep 1
say slowdrag 300 597 207 543
sleep 1
say keyup ctrl
sleep 2
say shot drag-copied
sleep 1

# Another program drags text, then a picture file, onto the page.
$TOOL source $RT/pic.png > /dev/dprintf 2>&1 &
sleep 5
say shot source-window
sleep 1
say slowdrag 1232 300 215 575
sleep 3
say shot drop-text
sleep 1
say slowdrag 1232 400 330 640
sleep 5
say shot drop-file
sleep 1

# Auto-scroll: select down past the bottom of the page view and hold.
say click 500 420
sleep 1
say click 500 420
sleep 1
say shot before-autoscroll
sleep 1
say press 300 420
sleep 1
say move 300 600
sleep 1
say move 300 700
sleep 1
say move 300 790
sleep 4
say shot autoscroll
sleep 1
say release
sleep 2
say shot after-autoscroll
sleep 1

sync
say done
