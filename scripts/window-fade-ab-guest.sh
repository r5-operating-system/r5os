#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# A window fades off the screen 8 to 20 s after launch while its program
# keeps running (File types, Keyboard). This asks one question: when the
# card (vram) has lost the window, does the in-guest screenshot release it?
# Run: AOMI_GUEST=scripts/window-fade-ab-guest.sh scripts/qemu-aomi.py <image> <out-dir>
#
# Per case: launch, +10 s a key without a click, then only the card is
# read (screendump + vram, no in-guest screenshot, so nothing locks the
# screen) at +13, +18, +23 and +28 s. Then one /bin/screenshot (it locks
# the screen and reads app_server's front buffer), and 3 s later the card
# again (<name>-6-vram-after). Read it as:
#   window in the screenshot and in vram-after, not in the earlier vram:
#     the read released a window stuck on the way to the card;
#   window in the screenshot, still not in vram-after: composed but the
#     copy to the card does not happen for it;
#   window in neither: app_server itself dropped it (hey answers say why).
# The in-guest pictures are in /boot/home/users/user/wfab/ (bfs_shell:
# cp myfs/home/users/user/wfab/<name>.png :<host path>).
say() { echo "aomi: $1" > /dev/dprintf; }
# every picture asked for so far is taken when this returns (qemu-aomi.py)
sync_host() { say sync; sleep 1; }
note() { echo "wfab: $1" > /dev/dprintf; }
LOG=/boot/system/var/log/syslog
DIR=/boot/home/users/user/wfab
mkdir -p $DIR
MARK=0
mark() { MARK=$(wc -l < $LOG); }
since() {
	tail -n +$((MARK + 1)) $LOG \
		| grep -a "app_server: \(animation\|gpu draw\|compose late\|start splash\|first desktop\)" \
		| while read l; do note "$1 log ${l#*app_server: }"; done
}
card() {
	say "shot wfab-$1"
	say "vram wfab-$1-vram"
	note "$1 card at $(date +%T)"
}
hs() {
	note "$1 ps $(ps | grep -c '[S]ettings') dbg=$(grep -a -c 'debug_server' $LOG)"
	for q in "count Window" "get Hidden of Window 0" "get Minimize of Window 0" \
			"get Workspaces of Window 0" "get Frame of Window 0"; do
		note "$1 hey $q = $(hey Settings $q 2>&1 | tr '\n' ' ' | cut -c1-160)"
	done
}
one() {
	# $1 name (never "$1" alone: qemu-aomi.py swaps the first one for its
	# URL), $2 page, $3 key
	mark
	/boot/system/preferences/Settings --page $2 > /dev/null 2>&1 &
	sleep 10
	card "$1-1-idle"
	say "key $3"
	sleep 3
	card "$1-2-13s"
	sleep 5
	card "$1-3-18s"
	sleep 5
	card "$1-4-23s"
	sleep 5
	card "$1-5-28s"
	say "mark hey-$1"
	hs "$1-before-read"
	timeout 30 /bin/screenshot -s $DIR/wfab-$1.png > /dev/null 2>&1
	note "$1 in-guest screenshot $? at $(date +%T)"
	# vram, screendump, vram again, each second for 8 s: QEMU's screendump
	# redraws only the lines it saw written, so a screendump with the
	# window between two vram dumps without it is a stale screendump; a
	# window that leaves vram between two seconds is a real change
	i=0
	while [ $i -lt 8 ]; do
		i=$((i + 1))
		say "vram wfab-$1-6-$i-a"
		say "shot wfab-$1-6-$i-shot"
		say "vram wfab-$1-6-$i-b"
		sleep 1
	done
	sync_host
	note "$1 screenshot file $(ls -l $DIR/wfab-$1.png 2>&1 | cut -c1-80)"
	hs "$1-after-read"
	since "$1"
	say "mark quit-$1"
	sync_host
	hey Settings quit > /dev/null 2>&1
	sleep 4
}
say start
sleep 20
one ft filetypes p
one kb keyboard p
one mouse mouse p
say done
