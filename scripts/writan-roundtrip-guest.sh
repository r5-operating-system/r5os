#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
# Planted as /boot/home/users/user/writantest by writan-roundtrip-qemu.py. Opens every
# Word and ODT sample in /boot/home/users/user/rt in Writan, saves it with File > Save as as
# q-<name>.docx and q-<name>.odt next to it, and opens both again. The
# host watches /dev/dprintf for "writan:" and takes the screenshots, presses
# the keys and types the names.
mkdir /tmp/writantest.lock 2>/dev/null || exit 0
echo "writan: start" > /dev/dprintf
# The desktop draws for a while after the boot script starts; with 20
# seconds the first Save as sometimes went nowhere.
sleep 45
screenmode 1280 800 32 >/dev/null 2>&1
RT=/boot/home/users/user/rt
WRITAN=application/x-vnd.R5-Writan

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
	echo "writan: shot $2" > /dev/dprintf
	sleep 1
	echo "writan: key ret" > /dev/dprintf
	sleep 6
	if [ -f "$RT/$1" ]; then
		echo "writan: saved $1 $(stat -c %s $RT/$1)" > /dev/dprintf
	else
		echo "writan: not-saved $1" > /dev/dprintf
	fi
}

# Until the document window answers (its looper is free once the file is
# laid out), at most 90 seconds; the time it took goes to the log.
wait_for_window() {
	start=$(date +%s)
	n=0
	while [ $n -lt 90 ]; do
		if hey $WRITAN get Title of Window 0 2>/dev/null 				| grep -q "Writan - "; then
			break
		fi
		sleep 1
		n=$((n + 1))
	done
	echo "writan: ready $1 $(($(date +%s) - start))s" > /dev/dprintf
}

open_and_shoot() {
	/boot/system/apps/Writan "$1" &
	wait_for_window "$2"
	sleep 3
	echo "writan: shot $2" > /dev/dprintf
	# Under QEMU a window sometimes draws only after the first shot.
	sleep 15
	echo "writan: shot $2-late" > /dev/dprintf
	sleep 2
}

# The first start after the boot is slow (fonts, dictionaries): once
# without a file, so the first sample is not measured with it.
/boot/system/apps/Writan &
wait_for_window warm-up
quit_writan

for file in $RT/word-*.docx $RT/odt-*.odt; do
	[ -f "$file" ] || continue
	base=$(basename "$file")
	base=${base%.*}
	quit_writan
	open_and_shoot "$file" "$base-open"
	save_as "q-$base.docx" "$base-panel-docx"
	save_as "q-$base.odt" "$base-panel-odt"
	echo "writan: shot $base-saved" > /dev/dprintf
	sleep 2
	quit_writan
	open_and_shoot "$RT/q-$base.docx" "$base-docx"
	quit_writan
	open_and_shoot "$RT/q-$base.odt" "$base-odt"
done

# The comment cards: Word's review sample at Writan's default window size.
quit_writan
if [ -f $RT/word-review.docx ]; then
	open_and_shoot $RT/word-review.docx cards
fi
quit_writan
sync
ls -l $RT > /dev/dprintf 2>&1
echo "writan: done" > /dev/dprintf
