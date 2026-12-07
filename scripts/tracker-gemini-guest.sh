#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The Tracker fixes from Gemini's review (7 Dec 2026), the guest side: what
# QEMU can show of the crash, race and speed rows. Run it with
#   TRTEST_GUEST=scripts/tracker-gemini-guest.sh \
#       python3 scripts/qemu-tracker-cleanup.py
# which plants it as /boot/home/trtest. It says on the serial port what the
# host has to do ("shot NAME", "key NAME", "keys A B", "drag X1 Y1 X2 Y2")
# and writes its findings to /boot/home/trtest-out/notes.txt.
#
# Times are in whole seconds (date +%s): they tell a hang from a normal
# load, not small differences.

T=application/x-vnd.Be-TRAK
out=/boot/home/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
shot() { sleep 3; say "shot $1"; sleep 3; }
note() { echo "$*" >> "$out/notes.txt"; }
now() { date +%s; }
frame() {
	hey $T get Frame of Window "$1" 2> /dev/null \
		| sed -n 's/.*BRect(\([^)]*\)).*/\1/p' | tr -d ',' | head -1
}
pose_count() {
	hey $T count Entry of Poses of Window "$1" 2> /dev/null \
		| sed -n 's/.*result.*[^0-9]\([0-9][0-9]*\).*/\1/p' | head -1
}
selected_count() {
	hey $T get Selection of Poses of Window "$1" 2> /dev/null \
		| grep -c "entry_ref"
}
tracker_alive() {
	if hey $T get Window 0 > /dev/null 2>&1; then
		echo alive
	else
		echo gone
	fi
}
# seconds one scripting round trip to Tracker takes; 0 or 1 is normal
probe() {
	a=$(now)
	hey $T get Frame of Window "$1" > /dev/null 2>&1
	echo $(($(now) - a))
}
# waits until window $1 shows $2 poses, at most $3 seconds; prints seconds
wait_poses() {
	a=$(now)
	while [ $(($(now) - a)) -lt "$3" ]; do
		[ "$(pose_count "$1")" = "$2" ] && break
		sleep 1
	done
	echo "$(($(now) - a)) s, $(pose_count "$1") poses"
}
close_window() { hey $T quit Window "$1" > /dev/null 2>&1; sleep 2; }
tracker_memory() {
	listarea "$(ps | awk '/Tracker/ {print $2; exit}')" 2> /dev/null \
		| tail -1
}

say start
n=0
while [ $n -lt 40 ] && ! hey application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"

# ---- rows 8, 9, 10: a folder of 2000 files, list and icon view -------------
mkdir -p /boot/home/big
i=0
while [ $i -lt 2000 ]; do
	: > "/boot/home/big/file-$i.txt"
	i=$((i + 1))
done
open /boot/home/big
note "big open (default view): $(wait_poses big 2000 120)"
note "big probe while open: $(probe big) s"
say "keys alt 3"; sleep 2           # list view
close_window big
open /boot/home/big
note "big list view: $(wait_poses big 2000 120)"
shot big-list
# row 24: select all 2000 with shift, one redraw
say "key home"; sleep 2
say "keys shift end"; sleep 4
note "big shift-select: $(selected_count big) selected, probe $(probe big) s"
shot big-shift-select
say "key home"; sleep 2
say "keys alt 1"; sleep 2           # icon view
close_window big
open /boot/home/big
note "big icon view: $(wait_poses big 2000 120)"
shot big-icon
# row 23: the lower part of an icon view is drawn after a scroll
say "key end"; sleep 3
shot big-icon-end

# ---- rows 5, 10: new files in an open icon window ---------------------------
a=$(now)
i=0
while [ $i -lt 50 ]; do
	: > "/boot/home/big/new-$i.txt"
	i=$((i + 1))
done
p1=$(probe big); p2=$(probe big)
note "50 new files: $(($(now) - a)) s, probes $p1 $p2 s, $(wait_poses big 2050 60)"
shot big-new-files
close_window big

# ---- row 22: rename many, a chain, and its undo ----------------------------
mkdir -p /boot/home/shift
for f in 2.txt 3.txt x.txt; do echo "$f" > "/boot/home/shift/$f"; done
open /boot/home/shift; sleep 6
say "keys alt 3"; sleep 4
say "keys alt a"; sleep 2
say "key f2"; sleep 2
say "keys shift 3"; sleep 2         # the pattern "#"
shot rename-shift-hint
say "key ret"; sleep 4
note "rename shift (want 1.txt 2.txt 3.txt): $(ls /boot/home/shift | tr '\n' ' ')"
say "keys alt z"; sleep 4
note "rename shift undo (want 2.txt 3.txt x.txt): $(ls /boot/home/shift | tr '\n' ' ')"
say "keys alt shift z"; sleep 4
note "rename shift redo (want 1.txt 2.txt 3.txt): $(ls /boot/home/shift | tr '\n' ' ')"
close_window shift

# ---- rows 3, 4, 7, 11: thumbnails ---------------------------------------
picture=$(find /boot/system/data -name '*.png' -size +4k 2> /dev/null | head -1)
note "thumbnail picture: $picture"
if [ -n "$picture" ]; then
	mkdir -p /boot/home/thumbs
	mem_before=$(tracker_memory)
	# row 4: the file is written and shown in the same second
	cp "$picture" /boot/home/thumbs/same-second.png
	# row 17: a picture the helper cannot read goes in its failed list
	head -c 4096 /boot/system/lib/libroot.so > /boot/home/thumbs/broken.png
	settype -t image/png /boot/home/thumbs/broken.png 2> /dev/null
	open /boot/home/thumbs
	i=0
	while [ $i -lt 200 ]; do
		cp "$picture" "/boot/home/thumbs/pic-$i.png"
		i=$((i + 1))
	done
	sleep 30
	note "thumbs: $(wait_poses thumbs 201 60)"
	note "same-second attribute: $(listattr /boot/home/thumbs/same-second.png \
		2> /dev/null | grep -c 'Media:Thumbnail')"
	note "broken.png in the helper's failed list (want 1): $(grep -c \
		broken.png /boot/home/config/cache/thumbnails/failed 2> /dev/null)"
	shot thumbs-icons
	# row 3: 500 redraws of thumbnails read from the attribute
	j=0
	while [ $j -lt 50 ]; do
		say "key end"; sleep 1
		say "key home"; sleep 1
		j=$((j + 1))
	done
	sleep 10
	note "same-second attribute after redraws: $(listattr \
		/boot/home/thumbs/same-second.png 2> /dev/null \
		| grep -c 'Media:Thumbnail')"
	mem_after=$(tracker_memory)
	note "tracker memory before: $mem_before"
	note "tracker memory after:  $mem_after"
	shot thumbs-after
	close_window thumbs
fi

# ---- row 2: a drop while the window it came from closes -------------------
mkdir -p /boot/home/dragfrom /boot/home/dragto
: > /boot/home/dragfrom/dragged.txt
open /boot/home/dragfrom; sleep 5
open /boot/home/dragto; sleep 5
hey $T set Frame of Window dragfrom to "BRect(40,60,340,360)" > /dev/null 2>&1
hey $T set Frame of Window dragto to "BRect(400,60,700,360)" > /dev/null 2>&1
sleep 3
say "keys alt a"; sleep 1
(sleep 1; hey $T quit Window dragfrom > /dev/null 2>&1) &
say "drag 120 140 550 200"; sleep 8
note "drop from a closing window: tracker $(tracker_alive), in dragto:" \
	"$(ls /boot/home/dragto | tr '\n' ' ')"
shot drag-closing
close_window dragto
close_window dragfrom

# ---- row 30: a folder 600 levels deep, past the limit of 512 -------------
# Built one level at a time: the whole path is longer than a path can be.
mkdir -p /boot/home/deep
(
	cd /boot/home/deep || exit
	i=0
	while [ $i -lt 600 ]; do
		mkdir d && cd d || break
		i=$((i + 1))
	done
	: > end.txt
)
open /boot/home; sleep 5
hey $T set Frame of Window home to "BRect(40,60,640,460)" > /dev/null 2>&1
sleep 2
# select "deep" by typing its name, then Duplicate (CopyFolder)
for k in d e e p; do say "key $k"; sleep 1; done
say "keys alt d"; sleep 20
note "duplicate of a 600-level folder: tracker $(tracker_alive)"
shot deep-duplicate
say "key ret"; sleep 3
# the copy stops at level 512 with one "Name too long" alert (Enter)
note "deep copy made: $(ls /boot/home | grep -c '^deep copy$')"
close_window home

# ---- rows 14, 27: a zip of 2000 files as a folder -------------------------
if command -v zip > /dev/null 2>&1; then
	(cd /boot/home && zip -qr big.zip big)
	a=$(now)
	open /boot/home/big.zip; sleep 5
	note "zip open: $(($(now) - a)) s, tracker $(tracker_alive)"
	shot zip-root
	close_window big
	# row 27: the Disks window and the Copy to / Move to menus list disks;
	# the open zip is not one of them (the menus share that list)
	open /; sleep 5
	shot zip-disks-window
else
	note "zip: no zip command in this image, skipped"
fi

note "end $(date)"
note "tracker: $(tracker_alive)"
ls -l /boot/home/Desktop >> "$out/notes.txt" 2>&1
r=0
for f in /boot/home/Desktop/*.report; do
	[ -f "$f" ] || continue
	r=$((r + 1))
	cp "$f" "$out/report-$r.txt"
	note "report-$r: $f"
done
rm -rf /boot/home/big /boot/home/big.zip /boot/home/shift /boot/home/thumbs \
	/boot/home/dragfrom /boot/home/dragto /boot/home/copysrc \
	/boot/home/deep "/boot/home/deep copy" 2> /dev/null
say "done"
