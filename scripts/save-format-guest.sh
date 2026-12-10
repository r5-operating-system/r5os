#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
# Planted as /boot/home/users/user/writantest by writan-roundtrip-qemu.py
# (R5_WRITAN_GUEST=scripts/save-format-guest.sh,
# R5_WRITAN_SIGNIN_SHOT=01-welcome: the host shoots the first screen before
# it presses Enter; on a fresh image that is the Welcome window, whose Enter
# is "Try R5"). Shots: the save panel of StyledEdit (any app's default
# button), Writan's Save as with the Format menu, the menu open, DOCX chosen,
# a second Save as that starts at DOCX (the last choice), and Sign in's
# screen through Deskbar's Switch user. The host takes the shots and presses
# the keys.
mkdir /tmp/writantest.lock 2>/dev/null || exit 0
echo "writan: start" > /dev/dprintf
sleep 40
screenmode 1280 800 32 >/dev/null 2>&1
sleep 5

RT=/boot/home/users/user/rt
WRITAN=application/x-vnd.R5-Writan

# "l t r b" of a BRect that hey printed.
rect() {
	grep BRect | sed 's/.*BRect(//; s/[^0-9., -]//g; s/,/ /g'
}

# The index of the window of $1 whose title has $2.
window_with() {
	i=0
	while [ $i -lt 12 ]; do
		if hey "$1" get Title of Window $i 2>/dev/null | grep -q "$2"; then
			echo $i
			return
		fi
		i=$((i + 1))
	done
	echo -1
}

# Any app: StyledEdit's save panel.
/boot/system/apps/StyledEdit &
sleep 8
echo "writan: key alt+shift+s" > /dev/dprintf
sleep 5
echo "writan: shot 02-styledit-save" > /dev/dprintf
sleep 2
echo "writan: key esc" > /dev/dprintf
sleep 1
hey application/x-vnd.Haiku-StyledEdit QUIT >/dev/null 2>&1
sleep 2

# Writan, a new document.
/boot/system/apps/Writan &
n=0
while [ $n -lt 90 ]; do
	hey $WRITAN get Title of Window 0 2>/dev/null | grep -q "Writan" && break
	sleep 1
	n=$((n + 1))
done
sleep 5
echo "writan: key alt+shift+s" > /dev/dprintf
sleep 5
echo "writan: shot 03-writan-save" > /dev/dprintf
sleep 2

panel=$(window_with $WRITAN Save)
echo "writan: panel window $panel" > /dev/dprintf
win=$(hey $WRITAN get Frame of Window $panel 2>/dev/null | rect)
field=$(hey $WRITAN get Frame of View format of Window $panel 2>/dev/null \
	| rect)
echo "writan: panel frame $win field $field" > /dev/dprintf
set -- $win
wl=${1%.*}; wt=${2%.*}
set -- $field
fl=${1%.*}; ft=${2%.*}; fr=${3%.*}; fb=${4%.*}
# the menu, right of the label, in the middle of the field
x=$((wl + fl + 90))
y=$((wt + (ft + fb) / 2))
echo "writan: click $x $y" > /dev/dprintf
sleep 3
echo "writan: shot 04-writan-menu" > /dev/dprintf
sleep 2
# the menu opens with the marked item (ODT) over the field; Word document
# is the next 26-pixel row
echo "writan: click $x $((y + 26))" > /dev/dprintf
sleep 3
echo "writan: shot 05-writan-docx" > /dev/dprintf
sleep 2
echo "writan: key ret" > /dev/dprintf
sleep 8
ls -l /boot/home/users/user/Document* 2>&1 | while read line; do
	echo "writan: file $line" > /dev/dprintf
done
for f in /boot/home/users/user/Document*; do
	echo "writan: type-of $f $(catattr -d BEOS:TYPE "$f" 2>/dev/null)" \
		> /dev/dprintf
done

# A second new document: Save as starts at the last choice.
echo "writan: key alt+n" > /dev/dprintf
sleep 8
echo "writan: key alt+shift+s" > /dev/dprintf
sleep 5
echo "writan: shot 06-writan-remembered" > /dev/dprintf
sleep 2
echo "writan: key esc" > /dev/dprintf
sleep 2
hey $WRITAN QUIT >/dev/null 2>&1
sleep 2
grep -a "save format" -c /boot/home/users/user/config/settings/Writan/Writan_settings \
	> /dev/null 2>&1 && echo "writan: settings has save format" > /dev/dprintf
# Sign in's screen: Deskbar's "Switch user" (Deskbar asks Login).
hey -s application/x-vnd.Be-TSKB 'swtu' > /dev/null 2>&1
echo "writan: switch user $?" > /dev/dprintf
sleep 12
echo "writan: shot 07-signin" > /dev/dprintf
sleep 2
echo "writan: done" > /dev/dprintf
