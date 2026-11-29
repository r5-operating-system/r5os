#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
#
# The notification looks in QEMU (R5 and Classic), the guest side.
# scripts/qemu-notifications.py plants this as /boot/home/ntest with the
# settings files in /boot/home/nset/ and starts it from the UserBootscript.
# It sends notifications with Haiku's notify, switches the settings file,
# the theme and the effects, and says on the serial port what the host
# should do: "shot NAME", "burst NAME COUNT", "click X Y", "frame L T R B".

T=r5-effects-test
N=application/x-vnd.Haiku-notification_server
out=/boot/home/ntests
set_file=/boot/home/config/settings/system/notifications
mkdir -p "$out"
say() { echo "ntest: $*" > /dev/dprintf 2> /dev/null; }
shot() { sleep "${2:-3}"; say "shot $1"; sleep 2; }
note() { echo "$*" >> "$out/notes.txt"; }
theme() { $T theme "$@" >> "$out/notes.txt" 2>&1; sleep 4; }
use() { cp /boot/home/nset/$1 "$set_file"; sleep 2; note "settings $1"; }
frame() {
	# the notification window's frame, to the host and the notes
	f=$(hey -s $N get Frame of Window 0 2>/dev/null | grep -o 'BRect(.*)')
	note "frame $1 $f"
	set -- $(echo "$f" | tr -d 'BRect(),' )
	L=${1%.*}; TOP=${2%.*}; R=${3%.*}; B=${4%.*}
	say "frame $L $TOP $R $B"
}
four() {
	# the four types in two groups (timeout 25 s)
	notify --group Mail --type information --title "New message" \
		--timeout 25 "Lunch at twelve? The usual place." > /dev/null 2>&1
	notify --group Mail --type important --title "Meeting moved" \
		--timeout 25 "The review starts at 15:00 in room 2." > /dev/null 2>&1
	notify --group Build --type error --title "Build failed" \
		--timeout 25 "jam: 2 targets failed to update" > /dev/null 2>&1
	notify --group Build --type progress --title "Copying files" \
		--messageID copy --progress 0.42 --timeout 25 "photos.zip" \
		> /dev/null 2>&1
}

say start
n=0
while [ $n -lt 30 ] && ! hey -s application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"
$T get >> "$out/notes.txt" 2>&1
$T theme get >> "$out/notes.txt" 2>&1
shot base

# R5 dark: the four types, two groups; the show measured by a burst
theme R5 dark
use r5-lr
shot base-dark
say "burst open 14"
notify --group Mail --type information --title "New message" \
	--timeout 25 "Lunch at twelve? The usual place." > /dev/null 2>&1
sleep 4
notify --group Mail --type important --title "Meeting moved" \
	--timeout 25 "The review starts at 15:00 in room 2." > /dev/null 2>&1
notify --group Build --type error --title "Build failed" \
	--timeout 25 "jam: 2 targets failed to update" > /dev/null 2>&1
notify --group Build --type progress --title "Copying files" \
	--messageID copy --progress 0.42 --timeout 25 "photos.zip" \
	> /dev/null 2>&1
shot r5-dark-types 4
frame r5-dark-types

# progress through MessageID, in place
notify --group Build --type progress --title "Copying files" \
	--messageID copy --progress 0.87 --timeout 25 "photos.zip" \
	> /dev/null 2>&1
shot r5-dark-progress-87 2
frame r5-dark-progress

# collapse the first group (Mail) with its chevron, open it again, then
# close it with its × (the window moves when it changes height)
say "click $((R - 36)) $((TOP + 15))"
shot r5-dark-collapsed 2
frame r5-dark-collapsed
say "click $((R - 36)) $((TOP + 15))"
sleep 3
frame r5-dark-expanded
say "click $((R - 16)) $((TOP + 15))"
say "burst close 10"
shot r5-dark-group-closed 3
frame r5-dark-closed
sleep 27

# a click starts OnClickApp (StyledEdit)
notify --group Click --type information --title "Open the editor" \
	--onClickApp application/x-vnd.Haiku-StyledEdit --timeout 25 \
	"Click this notification" > /dev/null 2>&1
sleep 3
frame click
say "click $(( (L + R) / 2 )) $(( B - 20 ))"
sleep 5
if hey -s application/x-vnd.Haiku-StyledEdit get Name of Window 0 \
		> /dev/null 2>&1; then
	note "click: StyledEdit runs"
else
	note "click: StyledEdit does not run"
fi
shot r5-dark-clicked 1
hey -s application/x-vnd.Haiku-StyledEdit quit > /dev/null 2>&1
sleep 2

# the positions
for p in ll ur ul deskbar; do
	use r5-$p
	notify --group Place --type information --title "Position $p" \
		--timeout 8 "Where the notification sits" > /dev/null 2>&1
	shot r5-dark-pos-$p 3
	frame pos-$p
	sleep 7
done
use r5-lr

# glass off, shadow off (the same card, opaque; no shadow)
$T frosted off >> "$out/notes.txt" 2>&1; sleep 3
four
shot r5-dark-glass-off 4
$T shadow off >> "$out/notes.txt" 2>&1; sleep 3
shot r5-dark-shadow-off 3
$T frosted on >> "$out/notes.txt" 2>&1
$T shadow on >> "$out/notes.txt" 2>&1
sleep 3
shot r5-dark-effects-back 2
sleep 27

# the themes: R5 light, R5 Modern dark and light (round corners); the
# switch with a notification open
four
shot r5-dark-before-theme 4
theme R5 light
shot r5-light 2
theme "R5 Modern" dark
shot modern-dark 2
theme "R5 Modern" light
shot modern-light 2
sleep 27

# Classic: Haiku's look, R5 light (the theme of a new system)
theme R5 light
use classic-lr
shot base-classic
four
shot classic-types 4
frame classic
notify --group Build --type progress --title "Copying files" \
	--messageID copy --progress 0.87 --timeout 25 "photos.zip" \
	> /dev/null 2>&1
shot classic-progress-87 2
# back to R5 while they are open: the style changes at once
use r5-lr
shot r5-light-from-classic 3
sleep 27

$T get >> "$out/notes.txt" 2>&1
$T theme get >> "$out/notes.txt" 2>&1
note "done $(date)"
say done
