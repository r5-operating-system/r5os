#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
# Planted as /boot/home/quilltest by quill-roundtrip-qemu.py. Opens every
# Word sample in /boot/home/rt in Quill, saves it with File > Save as as
# q-<name>.docx and q-<name>.odt next to it, and opens both again. The
# host watches /dev/dprintf for "quill:" and takes the screenshots, presses
# the keys and types the names.
mkdir /tmp/quilltest.lock 2>/dev/null || exit 0
echo "quill: start" > /dev/dprintf
# The desktop draws for a while after the boot script starts; with 20
# seconds the first Save as sometimes went nowhere.
sleep 45
screenmode 1280 800 32 >/dev/null 2>&1
RT=/boot/home/rt
QUILL=application/x-vnd.R5-Quill

quit_quill() {
	hey $QUILL QUIT >/dev/null 2>&1
	sleep 2
}

# File > Save as (Command-Shift-S; Command is Alt here), the whole name
# replaced, Return. The extension chooses the format.
save_as() {
	echo "quill: key alt+shift+s" > /dev/dprintf
	sleep 3
	echo "quill: key alt+a" > /dev/dprintf
	sleep 1
	echo "quill: type $1" > /dev/dprintf
	sleep 3
	echo "quill: shot $2" > /dev/dprintf
	sleep 1
	echo "quill: key ret" > /dev/dprintf
	sleep 6
	if [ -f "$RT/$1" ]; then
		echo "quill: saved $1 $(stat -c %s $RT/$1)" > /dev/dprintf
	else
		echo "quill: not-saved $1" > /dev/dprintf
	fi
}

open_and_shoot() {
	/boot/system/apps/Quill "$1" &
	sleep 7
	echo "quill: shot $2" > /dev/dprintf
	# Under QEMU a window sometimes draws only after the first shot.
	sleep 15
	echo "quill: shot $2-late" > /dev/dprintf
	sleep 2
}

for file in $RT/word-*.docx; do
	base=$(basename "$file" .docx)
	quit_quill
	open_and_shoot "$file" "$base-open"
	save_as "q-$base.docx" "$base-panel-docx"
	save_as "q-$base.odt" "$base-panel-odt"
	echo "quill: shot $base-saved" > /dev/dprintf
	sleep 2
	quit_quill
	open_and_shoot "$RT/q-$base.docx" "$base-docx"
	quit_quill
	open_and_shoot "$RT/q-$base.odt" "$base-odt"
done

# The comment cards: Word's review sample at Quill's default window size.
quit_quill
if [ -f $RT/word-review.docx ]; then
	open_and_shoot $RT/word-review.docx cards
fi
quit_quill
sync
ls -l $RT > /dev/dprintf 2>&1
echo "quill: done" > /dev/dprintf
