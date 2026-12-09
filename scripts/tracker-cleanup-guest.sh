#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Tracker clean-up round 1 in QEMU, the guest side (#3588, #3214, #3493,
# #3814, and the crash checks #1873 and #3481).
# scripts/qemu-tracker-cleanup.py plants this as /boot/home/users/user/trtest and starts
# it from the UserBootscript. It says on the serial port what the host has to
# do ("shot NAME", "key NAME", "keys A B", "click X Y", "rclick X Y",
# "drag X1 Y1 X2 Y2") and writes its own findings to /boot/home/users/user/trtest-out.

T=application/x-vnd.Be-TRAK
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
shot() { sleep 3; say "shot $1"; sleep 3; }
note() { echo "$*" >> "$out/notes.txt"; }
frame() {
	# "BRect(l, t, r, b)" of a Tracker window, as four numbers
	hey $T get Frame of Window "$1" 2> /dev/null \
		| sed -n 's/.*BRect(\([^)]*\)).*/\1/p' | tr -d ',' | head -1
}
selection() {
	hey $T get Selection of Poses of Window "$1" 2> /dev/null \
		| tr '\n' ' ' | sed 's/  */ /g'
}
tracker_alive() {
	if hey $T get Window 0 > /dev/null 2>&1; then
		echo alive
	else
		echo gone
	fi
}
close_window() { hey $T quit Window "$1" > /dev/null 2>&1; sleep 2; }

say start
n=0
while [ $n -lt 40 ] && ! hey application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"

# ---- #3588: PageUp, PageDown, End -------------------------------------------
open /boot/system/bin; sleep 20     # 500 files: wait until drawn
say "keys alt 3"; sleep 4          # list view
say "key home"; sleep 2
shot 3588-list-home
note "3588 home: $(selection bin)"
say "key pgdn"; sleep 2
shot 3588-list-pgdn1
note "3588 pgdn1: $(selection bin)"
say "key pgdn"; sleep 2
shot 3588-list-pgdn2
note "3588 pgdn2: $(selection bin)"
say "key pgup"; sleep 2
shot 3588-list-pgup
note "3588 pgup: $(selection bin)"
say "keys alt 1"; sleep 4          # icon view
say "key home"; sleep 2
shot 3588-icon-home
say "key end"; sleep 2
shot 3588-icon-end
say "keys alt 3"; sleep 3          # leave bin in list view as found
close_window bin

# ---- #3493: a symlink keeps its own name -----------------------------------
mkdir -p /boot/home/users/user/linktest
ln -sf /boot/home /boot/home/users/user/linktest/MyLink
ln -sf /boot/system /boot/home/users/user/linktest/SysLink
ln -sf /boot/home/users/user/config /boot/home/users/user/linktest/ConfLink
open /boot/home/users/user/linktest; sleep 8
say "keys alt 3"; sleep 4
shot 3493-links
close_window linktest

# ---- #3814: label width in icon view ----------------------------------------
mkdir -p /boot/home/users/user/labeltest
i=10
while [ $i -lt 80 ]; do
	: > "/boot/home/users/user/labeltest/A rather long file name, number $i, for the label width test.txt"
	i=$((i + 1))
done
open /boot/home/users/user/labeltest; sleep 8
say "keys alt 3"; sleep 4          # list view first, as in the report
shot 3814-list
say "keys alt 1"; sleep 5
say "key home"; sleep 2
shot 3814-icon-top
say "key end"; sleep 3
shot 3814-icon-end
close_window labeltest

# ---- #3214: an old thumbnail on a new file ----------------------------------
pic=$(find /boot/system -name '*.jpg' 2> /dev/null | head -1)
[ -z "$pic" ] && pic=$(find /boot/system -name '*.png' -size +20k 2> /dev/null | head -1)
[ -z "$pic" ] && pic=$(find /boot/system -name '*.png' 2> /dev/null | head -1)
note "3214 picture: $pic"
mkdir -p /boot/home/users/user/thumbtest
cp "$pic" /boot/home/users/user/thumbtest/photo.jpg
open /boot/home/users/user/thumbtest; sleep 6
say "keys alt 1"; sleep 10         # icon view; the thumbnail job runs
shot 3214-photo
note "2027 photo thumbnail attributes: $(listattr /boot/home/users/user/thumbtest/photo.jpg 2> /dev/null | grep -c Media:Thumbnail)"
first=$(ls -i /boot/home/users/user/thumbtest/photo.jpg | awk '{print $1}')
rm /boot/home/users/user/thumbtest/photo.jpg; sleep 1
reused=no
k=0
while [ $k -lt 40 ]; do
	echo "text $k" > "/boot/home/users/user/thumbtest/new$k.txt"
	ino=$(ls -i "/boot/home/users/user/thumbtest/new$k.txt" | awk '{print $1}')
	if [ "$ino" = "$first" ]; then
		reused="yes (new$k.txt)"
		break
	fi
	k=$((k + 1))
done
note "3214 photo inode $first, inode reused: $reused"
sleep 4
shot 3214-after
close_window thumbtest

# ---- Tracker 2027, step 2: folder sizes --------------------------------------
mkdir -p /boot/home/users/user/sizetest/big /boot/home/users/user/sizetest/small
dd if=/dev/zero of=/boot/home/users/user/sizetest/big/blob bs=1048576 count=20 \
	2> /dev/null
echo small > /boot/home/users/user/sizetest/small/note.txt
open /boot/home/users/user/sizetest; sleep 6
say "keys alt 3"; sleep 10        # list view; the sizes are counted
shot 2027-foldersize
say "keys alt a"; sleep 3         # the count line adds the selection size
shot 2027-foldersize-selection
note "2027 folder sizes: du big $(du -sk /boot/home/users/user/sizetest/big | cut -f1) KB"
close_window sizetest

# ---- Tracker 2027, step 4: rename many --------------------------------------
mkdir -p /boot/home/users/user/renametest
for f in a.txt b.txt c.jpg d.txt e.png; do echo "$f" > "/boot/home/users/user/renametest/$f"; done
open /boot/home/users/user/renametest; sleep 6
say "keys alt 3"; sleep 4
say "keys alt a"; sleep 2
say "key f2"; sleep 2
shot 2027-rename-field
for k in t r i p; do say "key $k"; sleep 1; done
shot 2027-rename-hint
say "key ret"; sleep 4
shot 2027-rename-done
note "2027 rename: $(ls /boot/home/users/user/renametest | tr '\n' ' ')"
say "keys alt z"; sleep 4         # one undo step puts all back
note "2027 rename undo: $(ls /boot/home/users/user/renametest | tr '\n' ' ')"
close_window renametest

# ---- Tracker 2027, step 1: thumbnails on a disk without attributes ----------
# The helper and the cache: the photo from #3214 again, thumbnail made by
# r5_thumbnailer; the cache path is only used off BFS, so here we check the
# helper ran and wrote the attribute.
note "2027 thumbnailer: $(roster 2> /dev/null | grep -c R5-Thumbnailer) running"
note "2027 cache: $(ls /boot/home/users/user/config/cache/thumbnails 2> /dev/null | wc -l) files"

# ---- #3481: Tracker while packages are removed -------------------------------
open /system/packages; sleep 8
removed=""
for p in vkquake2 quake2 sdl2_ttf sdl2_mixer sdl2_image; do
	if ls /system/packages | grep -q "^$p-"; then
		note "3481 removing $p: $(pkgman uninstall -y $p 2>&1 | tail -2 | tr '\n' ' ')"
		removed="$removed $p"
		[ $(echo $removed | wc -w) -ge 2 ] && break
	fi
done
note "3481 removed:$removed"
sleep 6
f=$(frame packages)
note "3481 window frame: $f"
if [ -n "$f" ]; then
	set -- $(echo "$f" | sed 's/[.][0-9]*//g')
	cx=$(( ($1 + $3) / 2 )); cy=$(( ($2 + $4) / 2 ))
	say "click $cx $cy"; sleep 2
	say "click $((cx + 40)) $((cy + 30))"; sleep 3
fi
shot 3481-after
note "3481 tracker: $(tracker_alive)"
close_window packages

# ---- #1873: an ActivityMonitor replicant on the Desktop ----------------------
/boot/system/apps/ActivityMonitor > /dev/null 2>&1 &
sleep 8
f=$(hey application/x-vnd.Haiku-ActivityMonitor get Frame of Window 0 \
	2> /dev/null | sed -n 's/.*BRect(\([^)]*\)).*/\1/p' | tr -d ',' | head -1)
note "1873 ActivityMonitor frame: $f"
shot 1873-monitor
if [ -n "$f" ]; then
	set -- $(echo "$f" | sed 's/[.][0-9]*//g')
	# the dragger: the 7 by 7 handle at the lower right of the activity view
	say "drag $(($3 - 4)) $(($4 - 4)) 420 420"; sleep 6
	shot 1873-dropped
	hey application/x-vnd.Haiku-ActivityMonitor quit > /dev/null 2>&1
	sleep 3
	shot 1873-replicant
	say "rclick 416 416"; sleep 3
	shot 1873-menu
	say "key down"; sleep 1
	say "key down"; sleep 1
	shot 1873-menu-item
	say "key ret"; sleep 6
	shot 1873-removed
fi
note "1873 tracker: $(tracker_alive)"

ls -l /boot/home/users/user/Desktop >> "$out/notes.txt" 2>&1
r=0
for f in /boot/home/users/user/Desktop/*.report; do
	[ -f "$f" ] || continue
	r=$((r + 1))
	cp "$f" "$out/report-$r.txt"
	note "report-$r: $f"
done
note "end $(date)"
say "done"
