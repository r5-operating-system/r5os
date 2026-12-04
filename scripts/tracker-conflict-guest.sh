#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Tracker 2027, step 3 in QEMU: the conflict question when a file is dragged
# onto a folder that already has one with that name, at the top and inside a
# merged folder. Run with
#   TRTEST_GUEST=scripts/tracker-conflict-guest.sh scripts/qemu-tracker-cleanup.py IMAGE OUT
# Same serial protocol as tracker-cleanup-guest.sh.

T=application/x-vnd.Be-TRAK
out=/boot/home/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
shot() { sleep 3; say "shot $1"; sleep 3; }
note() { echo "$*" >> "$out/notes.txt"; }
frame() {
	hey $T get Frame of Window "$1" 2> /dev/null \
		| sed -n 's/.*BRect(\([^)]*\)).*/\1/p' | tr -d ',' \
		| sed 's/[.][0-9]*//g' | head -1
}
place() {
	# window $1 at left $2, top $3, 420 by 260, in list view
	hey $T set Frame of Window "$1" to "BRect($2,$3,$(($2 + 420)),$(($3 + 260)))" \
		> /dev/null 2>&1
	sleep 2
}
close_window() { timeout 10 hey $T quit Window "$1" > /dev/null 2>&1; sleep 2; }
tracker_alive() {
	if hey $T get Window 0 > /dev/null 2>&1; then echo alive; else echo gone; fi
}

say start
n=0
while [ $n -lt 40 ] && ! hey application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"
shot conflict-desktop                # the host learns the screen size

# ---- a file onto a file with the same name -----------------------------------
mkdir -p /boot/home/cfsrc /boot/home/cfdest
echo new > /boot/home/cfsrc/same.txt
echo old > /boot/home/cfdest/same.txt
open /boot/home/cfsrc; sleep 6
say "keys alt 3"; sleep 3
place cfsrc 40 120
open /boot/home/cfdest; sleep 6
say "keys alt 3"; sleep 3
place cfdest 560 120
set -- $(frame cfsrc)
note "cfsrc frame: $*"
if [ -n "$1" ]; then
	say "drag $(($1 + 50)) $(($2 + 87)) 760 330"; sleep 14
	shot conflict-file
	note "conflict window: $(hey $T get Frame of Window 'File already there' 2>&1 | grep -c BRect)"
	say "key ret"; sleep 4             # Replace, the default button
	shot conflict-file-done
fi
note "cfdest/same.txt now: $(cat /boot/home/cfdest/same.txt 2>&1)"
note "cfsrc left: $(ls /boot/home/cfsrc | tr '\n' ' ')"
close_window cfsrc
close_window cfdest

# ---- a folder onto a folder: merged, the file inside asks -------------------
mkdir -p /boot/home/mgsrc/box /boot/home/mgdest/box
echo new > /boot/home/mgsrc/box/n.txt
echo only > /boot/home/mgsrc/box/only.txt
echo old > /boot/home/mgdest/box/n.txt
open /boot/home/mgsrc; sleep 6
say "keys alt 3"; sleep 3
place mgsrc 40 120
open /boot/home/mgdest; sleep 6
say "keys alt 3"; sleep 3
place mgdest 560 120
set -- $(frame mgsrc)
note "mgsrc frame: $*"
if [ -n "$1" ]; then
	say "drag $(($1 + 50)) $(($2 + 87)) 760 330"; sleep 14
	shot merge-inner
	say "key ret"; sleep 4             # Replace
	shot merge-done
fi
note "mgdest/box: $(ls /boot/home/mgdest/box | tr '\n' ' ')"
note "mgdest/box/n.txt now: $(cat /boot/home/mgdest/box/n.txt 2>&1)"
note "mgsrc left: $(ls -R /boot/home/mgsrc | tr '\n' ' ')"
close_window mgsrc
close_window mgdest

note "tracker: $(tracker_alive)"
r=0
for f in /boot/home/Desktop/*.report; do
	[ -f "$f" ] || continue
	r=$((r + 1))
	cp "$f" "$out/report-$r.txt"
	note "report-$r: $f"
done
note "end $(date)"
say "done"
