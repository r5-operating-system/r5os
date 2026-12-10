#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
# Planted as /boot/home/users/user/writantest by writan-roundtrip-qemu.py with
# R5_WRITAN_GUEST set to this file (code review fixes of 4 Dec 2026). Runs
# WritanHostileTest, opens the hostile samples for C1-C8 in Writan, and
# opens the normal DOCX, ODT and RTF in /boot/home/users/user/rt, types with Track
# changes on, drags the typed line and saves as DOCX and ODT. The host
# watches /dev/dprintf for "writan:" and takes the screenshots, presses the
# keys, clicks and types the names.
# Round 8 (review #4933) adds typing and Select all in a table cell and
# Replace all in a text with a comment.
mkdir /tmp/writantest.lock 2>/dev/null || exit 0
echo "writan: start" > /dev/dprintf
sleep 45
screenmode 1280 800 32 >/dev/null 2>&1
RT=/boot/home/users/user/rt
HOSTILE=/boot/home/users/user/hostile
WRITAN=application/x-vnd.R5-Writan

chmod 755 /boot/home/users/user/WritanHostileTest 2>/dev/null
/boot/home/users/user/WritanHostileTest $HOSTILE > /dev/dprintf 2>&1
echo "writan: test-exit $?" > /dev/dprintf

quit_writan() {
	hey $WRITAN QUIT >/dev/null 2>&1
	sleep 2
}

# File > Save as (Command-Shift-S; Command is Alt here), the whole name
# replaced, Return. The extension chooses the format.
save_as() {
	echo "writan: key alt+shift+s" > /dev/dprintf
	sleep 3
	echo "writan: key alt+a" > /dev/dprintf
	sleep 1
	echo "writan: type $1" > /dev/dprintf
	sleep 3
	echo "writan: key ret" > /dev/dprintf
	sleep 6
	if [ -f "$RT/$1" ]; then
		echo "writan: saved $1 $(stat -c %s $RT/$1)" > /dev/dprintf
	else
		echo "writan: not-saved $1" > /dev/dprintf
	fi
}

open_and_shoot() {
	/boot/system/apps/Writan "$1" &
	sleep 8
	echo "writan: shot $2" > /dev/dprintf
	sleep 10
	echo "writan: shot $2-late" > /dev/dprintf
	sleep 2
}

for name in dupe-image.docx fake-main.docx styl-count.stxt surrogates.rtf \
		control.rtf lengths.docx lengths.odt sections.docx sections.odt; do
	quit_writan
	cp $HOSTILE/$name $RT/$name
	open_and_shoot $RT/$name "hostile-${name%.*}-${name##*.}"
	case $name in
		control.rtf|lengths.docx|lengths.odt)
			base="${name%.*}-${name##*.}"
			save_as "q-$base.docx"
			save_as "q-$base.odt"
			;;
	esac
done

for ext in docx odt rtf; do
	quit_writan
	open_and_shoot $RT/normal.$ext "normal-$ext-open"
	# Track changes (Command-Shift-E), a click in the first lines of the
	# page, the end of that line, and a word typed there.
	echo "writan: key alt+shift+e" > /dev/dprintf
	sleep 2
	echo "writan: click 420 230" > /dev/dprintf
	sleep 1
	echo "writan: key end" > /dev/dprintf
	sleep 1
	echo "writan: type r5review" > /dev/dprintf
	sleep 3
	echo "writan: shot normal-$ext-typed" > /dev/dprintf
	sleep 1
	# The line, selected and dragged a few lines down.
	echo "writan: key shift+home" > /dev/dprintf
	sleep 2
	echo "writan: shot normal-$ext-selected" > /dev/dprintf
	sleep 1
	echo "writan: drag 330 230 330 330" > /dev/dprintf
	sleep 3
	echo "writan: shot normal-$ext-dragged" > /dev/dprintf
	sleep 1
	save_as "q-normal-$ext.docx"
	save_as "q-normal-$ext.odt"
	echo "writan: shot normal-$ext-saved" > /dev/dprintf
	sleep 2
	quit_writan
	open_and_shoot "$RT/q-normal-$ext.docx" "normal-$ext-again-docx"
	quit_writan
	open_and_shoot "$RT/q-normal-$ext.odt" "normal-$ext-again-odt"
done

# Review #4933 (round 8). The table written by WritanHostileTest: a click
# in the first cell, a word typed there, then Select all (Command-A), which
# selects only that cell's text, and a word typed over it.
quit_writan
cp $HOSTILE/cells.r5doc $RT/cells.r5doc
open_and_shoot $RT/cells.r5doc "round8-cells-open"
echo "writan: click 330 230" > /dev/dprintf
sleep 1
echo "writan: key end" > /dev/dprintf
sleep 1
echo "writan: type typed" > /dev/dprintf
sleep 3
echo "writan: shot round8-cell-typed" > /dev/dprintf
sleep 1
echo "writan: key alt+a" > /dev/dprintf
sleep 2
echo "writan: shot round8-cell-select-all" > /dev/dprintf
sleep 1
echo "writan: type over" > /dev/dprintf
sleep 3
echo "writan: shot round8-cell-over" > /dev/dprintf
sleep 1
save_as "q-cells.r5doc"

# Replace all with a comment in the text: "alpha" becomes "omega" twice,
# the comment on "beta" stays. Find bar (Command-F), the word, Tab to the
# replace field (past Previous and Next), the new word, Tab to Replace,
# Tab to Replace all, Space (qcode spc).
quit_writan
cp $HOSTILE/comments.r5doc $RT/comments.r5doc
open_and_shoot $RT/comments.r5doc "round8-comments-open"
echo "writan: key alt+f" > /dev/dprintf
sleep 2
echo "writan: type alpha" > /dev/dprintf
sleep 2
echo "writan: key tab" > /dev/dprintf
sleep 1
echo "writan: key tab" > /dev/dprintf
sleep 1
echo "writan: key tab" > /dev/dprintf
sleep 1
sleep 1
echo "writan: type omega" > /dev/dprintf
sleep 1
echo "writan: shot round8-replace-fields" > /dev/dprintf
sleep 1
echo "writan: key tab" > /dev/dprintf
sleep 1
echo "writan: key tab" > /dev/dprintf
sleep 1
echo "writan: key spc" > /dev/dprintf
sleep 1
sleep 3
echo "writan: shot round8-replace-all" > /dev/dprintf
sleep 1
save_as "q-comments.r5doc"
quit_writan
open_and_shoot "$RT/q-comments.r5doc" "round8-comments-again"

quit_writan
sync
ls -l $RT > /dev/dprintf 2>&1
echo "writan: done" > /dev/dprintf
