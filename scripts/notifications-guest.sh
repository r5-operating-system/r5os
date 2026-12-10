#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
#
# The notification looks in QEMU (R5 and Classic), the guest side.
# scripts/qemu-notifications.py plants this as /boot/home/users/user/ntest with the
# settings files in /boot/home/users/user/nset/ and starts it from the UserBootscript.
# It sends notifications with Haiku's notify, writes the settings file as
# the signed-in person (Settings does the same), switches the theme and the
# effects, and says on the serial port what the host should do:
# "shot NAME [BASE]" (a screendump; with BASE, where the card is, found by
# the pixels against the shot BASE), "burst NAME COUNT" (frames every 40
# ms), "clickcard BASE X Y" (a click in the card found against BASE: X and Y
# from its left and top, negative from its right and bottom).

T=r5-effects-test
out=/boot/home/users/user/ntests
set_dir=/boot/home/users/user/config/settings/system
set_file=$set_dir/notifications
mkdir -p "$out"
say() { echo "ntest: $*" > /dev/dprintf 2> /dev/null; }
shot() { sleep "${3:-3}"; say "shot $1 $2"; sleep 2; }
note() { echo "$*" >> "$out/notes.txt"; }
theme() { $T theme "$@" >> "$out/notes.txt" 2>&1; sleep 5; }
use() {
	# a new file, as the Settings page writes it (write, then rename)
	cp /boot/home/users/user/nset/$1 "$set_file.tmp" && mv "$set_file.tmp" "$set_file"
	note "settings $1: $?"
	sleep 2
}
send() {
	# send GROUP TYPE TITLE TEXT [more notify options]
	g=$1; t=$2; ti=$3; tx=$4; shift 4
	notify --group "$g" --type "$t" --title "$ti" "$@" "$tx" \
		> /dev/null 2>&1
}
four() {
	# the four types in two groups
	send Mail information "New message" \
		"Lunch at twelve? The usual place." --timeout ${1:-25}
	send Mail important "Meeting moved" \
		"The review starts at 15:00 in room 2." --timeout ${1:-25}
	send Build error "Build failed" "jam: 2 targets failed to update" \
		--timeout ${1:-25}
	send Build progress "Copying files" "photos.zip" --messageID copy \
		--progress 0.42 --timeout ${1:-25}
}

say start
n=0
while [ $n -lt 30 ] && ! hey -s application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date) uid $(id -u)"
ls -ld "$set_dir" >> "$out/notes.txt" 2>&1
ls -l "$set_file" >> "$out/notes.txt" 2>&1
$T get >> "$out/notes.txt" 2>&1
$T theme get >> "$out/notes.txt" 2>&1
# which notification servers run, and as whom (one per signed-in person)
teams() {
	echo "== $1" >> "$out/teams.txt"
	ps -a >> "$out/teams.txt" 2>&1
	roster >> "$out/teams.txt" 2>&1
	listport >> "$out/teams.txt" 2>&1
}
teams start
note "notification servers: $(ps | grep -c notification_server)"

# R5, dark: no settings file yet (R5 is the default). The show, measured
# by a burst from the moment notify starts.
theme R5 dark
# the desktop is drawn again after the first theme switch (Lavapipe, the
# first ~15 s); the host also waits for a base that shows the desktop
sleep 30
shot base-dark
say "burst open 40"
send Mail information "New message" "Lunch at twelve? The usual place." \
	--timeout 40
sleep 4
shot r5-dark-one base-dark
teams after-first
# the person's server answers hey (same uid): is its window there?
NS=application/x-vnd.Haiku-notification_server
notify --title "Check" --timeout 3 "notify reaches the server" > /dev/null 2>&1
note "notify exit $?"
note "windows: $(hey $NS count Window 2>&1 | tr '\n' ' ')"
for prop in Frame Hidden Workspaces Look Feel Title; do
	note "window $prop: $(hey $NS get $prop of Window 0 2>&1 | tr '
' ' ')"
done
# the Check row gone before the groups are clicked: a row that times out
# during a click moved the card under the pointer (run 15)
sleep 4
send Mail important "Meeting moved" "The review starts at 15:00 in room 2." \
	--timeout 40
send Build error "Build failed" "jam: 2 targets failed to update" \
	--timeout 40
send Build progress "Copying files" "photos.zip" --messageID copy \
	--progress 0.42 --timeout 40
shot r5-dark-types base-dark 4

# progress through MessageID, in place
send Build progress "Copying files" "photos.zip" --messageID copy \
	--progress 0.87 --timeout 40
shot r5-dark-progress-87 base-dark 2

# collapse the first group (Mail) with its chevron, open it again, then
# close it with its x (the second group stays: it fades and closes up)
say "clickcard base-dark -36 15"
shot r5-dark-collapsed base-dark 2
say "clickcard base-dark -36 15"
sleep 2
shot r5-dark-expanded base-dark 1
say "clickcard base-dark -16 15"
say "burst close 20"
shot r5-dark-group-closed base-dark 2
sleep 35

# a click starts OnClickApp (StyledEdit)
send Click information "Open the editor" "Click this notification" \
	--onClickApp application/x-vnd.Haiku-StyledEdit --timeout 25
sleep 3
say "clickcard base-dark 150 -16"
sleep 6
if hey -s application/x-vnd.Haiku-StyledEdit get Name of Window 0 \
		> /dev/null 2>&1; then
	note "click: StyledEdit runs"
else
	note "click: StyledEdit does not run"
fi
shot r5-dark-clicked base-dark 1
hey -s application/x-vnd.Haiku-StyledEdit quit > /dev/null 2>&1
sleep 25

# the positions (the file now exists: the server watches it)
for p in ll ur ul deskbar lr; do
	use r5-$p
	send Place information "Position $p" "Where the notification sits" \
		--timeout 6
	shot r5-dark-pos-$p base-dark 3
	sleep 6
done

# glass off, shadow off (the same card, opaque; no shadow)
$T frosted off >> "$out/notes.txt" 2>&1; sleep 3
four 30
shot r5-dark-glass-off base-dark 4
$T shadow off >> "$out/notes.txt" 2>&1; sleep 3
shot r5-dark-shadow-off base-dark 3
$T frosted on >> "$out/notes.txt" 2>&1
$T shadow on >> "$out/notes.txt" 2>&1
sleep 3
shot r5-dark-effects-back base-dark 2
sleep 30

# the themes while notifications are open: R5 light, R5 Modern dark and
# light (round corners)
four 60
shot r5-dark-before-theme base-dark 4
theme R5 light
shot r5-light base-dark 2
theme "R5 Modern" dark
shot modern-dark base-dark 2
theme "R5 Modern" light
shot modern-light base-dark 2
sleep 50

# Classic: Haiku's look, in R5 light (the theme of a new system)
theme R5 light
shot base-light
use classic-lr
four 40
shot classic-types base-light 4
send Build progress "Copying files" "photos.zip" --messageID copy \
	--progress 0.87 --timeout 40
shot classic-progress-87 base-light 2
# back to R5 while they are open: the style changes at once
use r5-lr
shot r5-light-from-classic base-light 3
sleep 40

# R5 light on its own: the four types and the progress update in place
four 40
shot r5-light-types base-light 4
send Build progress "Copying files" "photos.zip" --messageID copy 	--progress 0.87 --timeout 40
shot r5-light-progress-87 base-light 2
sleep 45

# over a busy backdrop: a Tracker window behind the card, so the glass of
# the card and of the icon tile can be seen (light, then dark)
open /boot/system/apps
sleep 5
hey -s application/x-vnd.Be-TRAK set Frame of Window apps to 	"BRect(520,280,1270,790)" >> "$out/notes.txt" 2>&1
sleep 3
shot base-busy-light
four 40
shot r5-light-busy base-busy-light 4
sleep 45
theme R5 dark
sleep 15
shot base-busy-dark
four 40
shot r5-dark-busy base-busy-dark 4
sleep 45

$T get >> "$out/notes.txt" 2>&1
$T theme get >> "$out/notes.txt" 2>&1
note "done $(date)"
say done
