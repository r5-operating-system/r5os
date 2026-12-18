#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# A window fades off the screen while its program keeps running.
# Run: AOMI_GUEST=scripts/window-fade-guest.sh scripts/qemu-aomi.py <image> <out-dir>
# Each case starts Settings on a page from this background shell, waits,
# takes a shot, sends one key without a click, takes two more shots, and
# notes ps, the hey answers (with Minimize) and the compositor's lines
# since the start. The last case clicks into the window first (control).
#
# Every QEMU screendump (aomi: shot) has a twin taken inside the guest with
# /bin/screenshot, which asks app_server for its own picture of the screen.
# They are in /boot/home/users/user/wf/ (copy them out of out/aomi.image
# with bfs_shell: cp myfs/home/users/user/wf/<name>.png :<host path>).
# The same shot in both: what the screen really showed. The window only
# missing in the screendump: QEMU's headless display, not R5. Run it once
# with AOMI_DISPLAY=none (the failing runs) and once with AOMI_DISPLAY=gtk.
# Each shot also gets wf-<name>-vram.png: the card's memory itself. Window
# in vram but not in the screendump: QEMU's display, not R5. Window in the
# in-guest screenshot but not in vram: R5 put the wrong pixels on the card.
say() { echo "aomi: $1" > /dev/dprintf; }
# every picture asked for so far is taken when this returns (qemu-aomi.py)
sync_host() { say sync; sleep 1; }
note() { echo "wf: $1" > /dev/dprintf; }
LOG=/boot/system/var/log/syslog
MARK=0
mark() { MARK=$(wc -l < $LOG); }
since() {
	tail -n +$((MARK + 1)) $LOG \
		| grep -a "app_server: \(animation\|gpu draw\|compose late\|start splash\|first desktop\)" \
		| while read l; do note "$1 log ${l#*app_server: }"; done
}
mkdir -p /boot/home/users/user/wf
twin() {
	say "shot wf-$1"
	say "vram wf-$1-vram"
	sync_host
	timeout 30 /bin/screenshot -s /boot/home/users/user/wf/wf-$1.png \
		> /dev/null 2>&1
	note "$1 in-guest screenshot $?"
}
pst() { note "$1 ps $(ps | grep -c '[S]ettings') dbg=$(grep -a -c 'debug_server' $LOG)"; }
hs() {
	for q in "count Window" "get Hidden of Window 0" "get Minimize of Window 0" \
			"get Workspaces of Window 0" "get Frame of Window 0"; do
		note "$1 hey $q = $(hey Settings $q 2>&1 | tr '\n' ' ' | cut -c1-160)"
	done
}
one() {
	# $1 name (not quoted as "$1" alone: qemu-aomi.py swaps the first one
	# for its URL), $2 page, $3 key ("-" for none)
	mark
	/boot/system/preferences/Settings --page $2 > /dev/null 2>&1 &
	sleep 10
	twin "$1-idle"
	pst "$1-idle"
	hs "$1-idle"
	if [ "$3" != "-" ]; then
		say "key $3"
	fi
	sleep 3
	twin "$1-after"
	pst "$1-after"
	hs "$1-after"
	sleep 5
	twin "$1-late"
	since "$1"
	sync_host
	hey Settings quit > /dev/null 2>&1
	sleep 4
}
say start
sleep 20
one ft filetypes p
one kb keyboard p
one snd sound -
one mouse mouse p
# control: a click into the window first, then the key
mark
/boot/system/preferences/Settings --page keyboard > /dev/null 2>&1 &
sleep 10
say "click 700 600"
sleep 1
say "key p"
sleep 3
twin click-after
pst click-after
hs click-after
since click
sync_host
hey Settings quit > /dev/null 2>&1
sleep 4
say done
