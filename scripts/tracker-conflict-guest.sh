#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Tracker 2027, step 3 in QEMU: the conflict question, for a file at the top
# and for a file inside a merged folder, answered with Replace, Skip, Keep
# both, and Replace with "Do the same for the other files". Then the crash
# check #1873 (an ActivityMonitor replicant on the Desktop).
#
# A QMP mouse drag does not reach Tracker as a drag, so the copy is started
# with File > Copy to's own message through /boot/home/users/user/trcopy
# (scripts/trcopy.cpp), and the buttons get the message they send.
#   TRTEST_GUEST=scripts/tracker-conflict-guest.sh \
#   TRTEST_EXTRA=/path/to/trcopy scripts/qemu-tracker-cleanup.py IMAGE OUT
# Same serial protocol as tracker-cleanup-guest.sh.

T=application/x-vnd.Be-TRAK
out=/boot/home/users/user/trtest-out
tc=/boot/home/users/user/trcopy
mkdir -p "$out"
chmod +x $tc
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
shot() { sleep 3; say "shot $1"; sleep 3; }
note() { echo "$*" >> "$out/notes.txt"; }
asking() {
	# wait up to 20 s for the conflict window
	k=0
	while [ $k -lt 20 ]; do
		[ "$($tc asking)" = 1 ] && { echo yes; return; }
		sleep 1; k=$((k + 1))
	done
	echo no
}
settle() {
	# wait until no conflict window is open and the copy had time to finish
	k=0
	while [ $k -lt 20 ] && [ "$($tc asking)" = 1 ]; do sleep 1; k=$((k + 1)); done
	sleep 3
}
show() { echo "$1: $(cat "$1" 2>&1)"; }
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

s=/boot/home/users/user/cfsrc
mkdir -p $s/box
echo new > $s/same.txt
echo new > $s/box/n.txt
echo only > $s/box/only.txt
for d in cfA cfB cfC; do
	mkdir -p /boot/home/users/user/$d/box
	echo old > /boot/home/users/user/$d/same.txt
	echo old > /boot/home/users/user/$d/box/n.txt
done
open $s; sleep 8
say "keys alt 3"; sleep 3

# ---- Replace: a file, then a file inside a merged folder --------------------
note "A file: $($tc select cfsrc $s/same.txt) $($tc copy cfsrc /boot/home/users/user/cfA)"
note "A file asks: $(asking)"
shot conflict-file
note "$($tc answer 3)"; settle
note "A $(show /boot/home/users/user/cfA/same.txt) (want new)"

note "A box: $($tc select cfsrc $s/box) $($tc copy cfsrc /boot/home/users/user/cfA)"
note "A box asks: $(asking)"
shot conflict-merged
note "$($tc answer 3)"; settle
note "A $(show /boot/home/users/user/cfA/box/n.txt) (want new)"
note "A box: $(ls /boot/home/users/user/cfA/box | tr '\n' ' ') (want n.txt only.txt)"

# ---- Skip ------------------------------------------------------------------
note "B file: $($tc select cfsrc $s/same.txt) $($tc copy cfsrc /boot/home/users/user/cfB)"
note "B file asks: $(asking)"
note "$($tc answer 1)"; settle
note "B $(show /boot/home/users/user/cfB/same.txt) (want old)"
note "B box: $($tc select cfsrc $s/box) $($tc copy cfsrc /boot/home/users/user/cfB)"
note "B box asks: $(asking)"
note "$($tc answer 1)"; settle
note "B $(show /boot/home/users/user/cfB/box/n.txt) (want old)"
note "B box: $(ls /boot/home/users/user/cfB/box | tr '\n' ' ') (want n.txt only.txt)"

# ---- Keep both ---------------------------------------------------------------
note "B keep: $($tc select cfsrc $s/same.txt) $($tc copy cfsrc /boot/home/users/user/cfB)"
note "B keep asks: $(asking)"
note "$($tc answer 2)"; settle
note "B now: $(ls /boot/home/users/user/cfB | tr '\n' '|') (want same.txt and a copy)"
for f in /boot/home/users/user/cfB/*copy*; do note "B $(show "$f") (want new)"; done

# ---- Replace for all: the file at the top answers for the one inside -------
note "C both: $($tc select cfsrc $s/same.txt $s/box) $($tc copy cfsrc /boot/home/users/user/cfC)"
note "C asks: $(asking)"
shot conflict-forall
note "$($tc answer 3 all)"; sleep 4
note "C asks again: $($tc asking) (want 0)"
settle
note "C $(show /boot/home/users/user/cfC/same.txt) (want new)"
note "C $(show /boot/home/users/user/cfC/box/n.txt) (want new)"
note "source kept: $(cat $s/same.txt $s/box/n.txt | tr '\n' ' ')"
note "tracker after copies: $(tracker_alive)"
hey $T quit Window cfsrc > /dev/null 2>&1; sleep 2

# ---- #1873: an ActivityMonitor replicant on the Desktop ----------------------
/boot/system/apps/ActivityMonitor > /dev/null 2>&1 &
sleep 8
f=$(hey application/x-vnd.Haiku-ActivityMonitor get Frame of Window 0 \
	2> /dev/null | sed -n 's/.*BRect(\([^)]*\)).*/\1/p' | tr -d ',' \
	| sed 's/[.][0-9]*//g' | head -1)
note "1873 ActivityMonitor frame: $f"
shot 1873-monitor
if [ -n "$f" ]; then
	set -- $f
	# the dragger: the 7 by 7 handle at the lower right of the activity view
	say "drag $(($3 - 4)) $(($4 - 4)) 420 420"; sleep 14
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

r=0
for f in /boot/home/users/user/Desktop/*.report; do
	[ -f "$f" ] || continue
	r=$((r + 1))
	cp "$f" "$out/report-$r.txt"
	note "report-$r: $f"
done
note "end $(date)"
say "done"
