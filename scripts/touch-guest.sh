#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Fingers on a touch screen in QEMU, the guest side (docs/design/TOUCH.md,
# steps 1 to 4). On a private copy of r5-os.image, in WSL, after
# scripts/build-stability-tests.sh OUT-OF-TESTS:
#
#   R5_MS_TOUCH=1 R5_MS_GUEST=scripts/touch-guest.sh \
#       R5_MS_FILE=OUT-OF-TESTS/touch_view_test \
#       scripts/qemu-multiscreen.py IMAGE OUT
#
# Not here: palms and a pen on the screen. QEMU's touch screen says nothing
# about palms, and its usb-wacom-tablet is a drawing tablet with a driver of
# its own (input/wacom). scripts/test-touch-hid.cpp and
# scripts/test-touch-gestures.cpp have both.
#
# The host moves the finger and compares screendumps; this script reads what
# came of it with hey. The run ends with exit 1 when a step had no effect.
#
# StyledEdit shows lines of exactly 20 characters. A tap puts the caret in the
# line under the finger, so its offset / 20 is the line at that place: how far
# a page has scrolled is measured, not guessed.

out=/boot/home/users/user/mstests
mkdir -p "$out"
say() { echo "mstest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
ok() { note "ok: $*"; say "ok $*"; }
fail() { note "FAIL: $*"; say "fail $*"; }
# The host looks twice a second; a step has its own time on top.
finger() { say "touch $*"; sleep 3; }
shot() { say "shot $1"; sleep 3; }

# "start end" of the selection
selection() {
	hey StyledEdit get selection of View textview of Window 1 2>/dev/null \
		| sed -n 's/.*"result".*: *\([0-9][0-9]*\).*/\1/p' | tr '\n' ' '
}
selected() { set -- $(selection); echo $((${2:-0} - ${1:-0})); }
# the line at the height $1, by a tap there
line_at() {
	finger "300,$1" 60 up
	set -- $(selection)
	[ -n "$1" ] && echo $(($1 / 20))
}
frame() {
	hey StyledEdit get Frame of Window 1 2>/dev/null \
		| sed -n 's/.*BRect(\([-0-9]*\)[.0-9]*, *\([-0-9]*\).*/\1 \2/p'
}

say start
n=0
while ! hey Deskbar get Name of Window 0 > /dev/null 2>&1 && [ $n -lt 90 ]; do
	sleep 2
	n=$((n + 1))
done
sleep 15
if grep -a "virtio_input" /var/log/syslog >> "$out/notes.txt"; then :; fi

file=/boot/home/users/user/lines.txt
awk 'BEGIN { for (i = 0; i < 2000; i++) printf "%05dabcdefghijklmn\n", i }' \
	> "$file"
/boot/system/apps/StyledEdit "$file" &
sleep 6
hey StyledEdit set Frame of Window 1 to "BRect(100,100,760,600)" > /dev/null
sleep 2
say "tap 1000 500"
sleep 2
shot base

# 1. A tap: the caret is under the finger, and two taps select a word.
top=$(line_at 200)
bottom=$(line_at 520)
note "tap: line $top at 200, line $bottom at 520"
if [ -n "$top" ] && [ -n "$bottom" ] && [ $((bottom - top)) -gt 5 ]; then
	ok "tap: caret in line $top and line $bottom"
else
	fail "tap: line '$top' at 200, '$bottom' at 520"
	bottom=${bottom:-1}; top=${top:-0}
fi
rows=$((bottom - top))
[ $rows -gt 0 ] || rows=1
finger 300,300 60 up 120 300,300 60 up
word=$(selected)
[ "$word" -gt 0 ] && ok "double tap: $word characters" \
	|| fail "double tap selected nothing"
finger 300,200 60 up

# 2. A finger that slides scrolls, and selects nothing. It rests before it is
# lifted: the page stays where it was put. 200 pixels up, less the few that
# decide that it is a slide.
finger 300,500 60 ">300,300,400" 300 up
range=$(selected)
line=$(line_at 200)
moved=$(((${line:-0} - top) * 320 / rows))
note "slide: line ${line:-?} at 200, $moved pixels, $range selected"
[ "$range" -eq 0 ] || fail "slide: it selected $range characters"
if [ $moved -ge 130 ] && [ $moved -le 225 ]; then
	ok "slide: $moved of 200 pixels"
else
	fail "slide: $moved of 200 pixels"
fi

# A flick goes on after the finger is lifted.
finger 300,500 20 ">300,300,120" up
sleep 3
line2=$(line_at 200)
moved=$(((${line2:-0} - ${line:-0}) * 320 / rows))
if [ $moved -ge 300 ]; then
	ok "flick: $moved pixels for 200"
else
	fail "flick: $moved pixels for 200"
fi
# And back.
finger 300,300 60 ">300,500,400" 300 up
line=$(line_at 200)
[ "${line:-0}" -lt "${line2:-0}" ] && ok "slide down: line $line" \
	|| fail "slide down: line '$line' after '$line2'"

# 3. Held first and then moved is a drag: it selects.
finger 300,250 800 ">300,350,400" 100 up
range=$(selected)
[ "$range" -gt 0 ] && ok "hold and drag: $range characters" \
	|| fail "hold and drag selected nothing"
finger 300,200 60 up

# 4. The tab moves the window at once, without holding.
set -- $(frame)
x=$1; y=$2
finger 160,84 40 ">260,134,400" 100 up
set -- $(frame)
note "window: $x $y to $1 $2"
dx=$((${1:-0} - ${x:-0})); dy=$((${2:-0} - ${y:-0}))
if [ $dx -ge 97 ] && [ $dx -le 103 ] && [ $dy -ge 47 ] && [ $dy -le 53 ]; then
	ok "tab: the window moved $dx,$dy"
else
	fail "tab: the window moved $dx,$dy instead of 100,50"
fi
hey StyledEdit set Frame of Window 1 to "BRect(100,100,760,600)" > /dev/null
sleep 2

# 5. Press and hold on the desktop: the circle, and the menu on lift.
say "tap 1000 700"
sleep 2
shot arrow
finger 900,300 900
shot held
say "same arrow held 950 340 1030 440 0"
say "differs arrow held 870 270 930 330 200"
# the arrow of the mouse is gone while a finger is used
say "differs arrow held 995 695 1020 725 20"
say "touch up"
sleep 3
shot menu
say "differs arrow menu 950 340 1030 440 200"
finger 850,600 60 up
shot closed
say "same arrow closed 850 270 1060 450 0"
say "same held closed 995 695 1020 725 0"
# and back with the mouse, which has to move: it was left at 1000,700
say "tap 980 690"
sleep 1
say "tap 1000 700"
sleep 2
shot mouse
say "differs closed mouse 995 695 1020 725 20"

# 6. A tap opens the Deskbar menu, a tap beside it closes it.
finger 1151,33 60 up
shot deskbar
say "differs mouse deskbar 700 0 1279 799 10000"
finger 850,650 60 up
sleep 1

# 7. A mouse stays a mouse: a drag selects at once and scrolls nothing.
say "drag 300 250 300 350"
sleep 3
range=$(selected)
[ "$range" -gt 0 ] && ok "mouse drag: $range characters" \
	|| fail "the mouse selected nothing"
now=$(line_at 200)
[ "$now" = "$line" ] && ok "mouse drag: the page stayed at line $now" \
	|| fail "mouse drag: line '$now' instead of '$line'"

# 8. Two fingers. StyledEdit does not know a pinch: they scroll it, and
# nothing is selected.
finger 300,500+400,500 60 ">300,300+400,300,400" 300 up
range=$(selected)
line2=$(line_at 200)
moved=$(((${line2:-0} - ${now:-0}) * 320 / rows))
[ "$range" -eq 0 ] || fail "two fingers: they selected $range characters"
if [ $moved -ge 130 ] && [ $moved -le 225 ]; then
	ok "two fingers: $moved of 200 pixels"
else
	fail "two fingers: $moved of 200 pixels"
fi
finger 300,300+400,300 60 ">300,500+400,500,400" 300 up
now=$(line_at 200)

# What a view gets that asks for fingers (distro/tests/interface/
# touch_view_test.cpp: the window is at 700,100, a view is 250 wide). The
# file is what it printed.
events="$out/touch-view.txt"
view=/tmp/touch_view_test
# the last line of the kind $1 $2, and how many there are
last() { grep "^$1 $2 " "$events" | tail -n 1; }
count() { grep -c "^$1" "$events"; }
if cp /boot/home/users/user/mstest-file $view 2> /dev/null; then
	chmod 755 $view
	$view > "$events" 2>&1 &
	viewer=$!
	sleep 4
	shot views

	# apart around 825,300: 60 pixels become 180
	finger 795,300+855,300 60 ">735,300+915,300,500" 100 up
	set -- $(last left pinch)
	note "pinch: $*"
	scale=$(echo "${4:-0}" | tr -d .)
	if [ "${3:-0}" = 3 ] && [ "$scale" -ge 200 ] && [ "$scale" -le 310 ] \
		&& [ "${5:-0}" -ge 122 ] && [ "$5" -le 128 ] \
		&& [ "${6:-0}" -ge 197 ] && [ "$6" -le 203 ]; then
		ok "pinch: $4 at $5,$6"
	else
		fail "pinch: '$*'"
	fi
	[ "$(grep -c '^left pinch 1 1.00 ' "$events")" = 1 ] \
		|| fail "pinch: it did not begin once with 1"

	# in the same view, both the same way: it scrolls and does not pinch
	before=$(count "left pinch")
	finger 795,400+855,400 60 ">795,300+855,300,400" 300 up
	moved=$(awk '/^left wheel/ { y += $5 } END { print int(y) }' "$events")
	if [ "$(count "left pinch")" = "$before" ] && [ "$moved" -ge 60 ] \
		&& [ "$moved" -le 125 ]; then
		ok "scroll beside pinch: $moved of 100"
	else
		fail "scroll beside pinch: $moved of 100"
	fi

	# every finger, and no mouse for them
	finger 1000,200 100 "1000,200+1100,300" 100 \
		">1020,200+1100,330,200" 100 up2 100 up
	grep "^right" "$events" >> "$out/notes.txt"
	if grep -q "^right touch 1 [0-9]*:1:50:100$" "$events" \
		&& grep -Eq "^right touch 2 [0-9]+:[23]:[0-9]+:100 [0-9]+:1:(149|150):(199|200|201)$" \
			"$events" \
		&& grep -Eq "^right touch 2 .* [0-9]+:4:" "$events" \
		&& grep -Eq "^right touch 1 [0-9]+:4:" "$events"; then
		ok "every finger: $(count "right touch") messages"
	else
		fail "every finger: see notes.txt"
	fi
	[ "$(count "right down")" = 0 ] && [ "$(count "right wheel")" = 0 ] \
		|| fail "every finger: the view got a mouse or a wheel too"
	kill $viewer 2> /dev/null
	sleep 2
else
	fail "no touch_view_test: give it with R5_MS_FILE"
fi

# 9. The administrator prompt takes a tap: a finger is a real input device.
# Places as in scripts/admin-prompt-guest.sh and the prompt itself (centered,
# 1280x800).
grants=/boot/system/settings/r5-machine-unlock
/boot/system/preferences/Settings --page display > /dev/null 2>&1 &
sleep 10
before=$(cat $grants 2> /dev/null)
shot settings
finger 240,677 60 up
sleep 3
shot prompt
say "differs settings prompt 0 0 1279 799 100000"
finger 536,502 60 up
sleep 3
shot unlocked
after=$(cat $grants 2> /dev/null)
note "unlock before: $before"
note "unlock after: $after"
[ -n "$after" ] && [ "$after" != "$before" ] \
	&& ok "administrator prompt: Yes with a finger" \
	|| fail "administrator prompt: the tap on Yes was not taken"
# The page the lock opened comes back: the prompt is gone.
say "differs prompt unlocked 0 0 1279 799 100000"

# 10. The Touch screen page. "Try it" is the right half of the page and names
# what the finger did; a change reaches input_server (its line in the syslog)
# and is written for the person. QEMU's touch screen has no pen and its
# screens have no monitor key, so there is no Pen box and only "Automatic".
hey Settings quit > /dev/null 2>&1
sleep 3
/boot/system/preferences/Settings --page touchscreen > /dev/null 2>&1 &
sleep 10
shot touchpage
# A box set over scripting says nothing to its page: the message does.
set_box() {
	hey Settings set Value of View "$1" of Window 0 to "$2" > /dev/null 2>&1
	hey Settings "$3" of View touchscreen of Window 0 > /dev/null 2>&1
}
touched() { grep -a "input_server: touch screens" /var/log/syslog | tail -n 1; }
set -- $(hey Settings get Frame of View try of Window 0 2>/dev/null \
	| sed -n 's/.*BRect(\([-0-9]*\)[.0-9]*, *\([-0-9]*\)[.0-9]*, *\([-0-9]*\)[.0-9]*, *\([-0-9]*\).*/\1 \2 \3 \4/p')
note "try: $*"
if [ $# -ne 4 ]; then
	fail "touch page: no field to try it"
else
	finger 950,420 60 up
	shot trytap
	say "differs touchpage trytap 720 220 1140 640 150"
	finger 950,420 900 up
	shot tryhold
	say "differs trytap tryhold 720 220 1140 640 150"
	finger 950,460 60 ">950,360,400" 300 up
	shot tryscroll
	say "differs tryhold tryscroll 720 220 1140 640 150"
	finger 920,420+980,420 60 ">860,420+1040,420,500" 100 up
	shot trypinch
	say "differs tryscroll trypinch 720 220 1140 640 150"
fi
settings=/boot/home/users/user/config/settings/Touchscreen_settings
set_box circle 0 tsCi
sleep 2
note "circle off: $(touched)"
case "$(touched)" in
	*"on, hold 500 ms, no circle"*) ok "touch page: no circle" ;;
	*) fail "touch page: no circle: $(touched)" ;;
esac
[ -s "$settings" ] && ok "touch page: the settings are written" \
	|| fail "touch page: no $settings"
# Off: a tap does nothing. There is a mouse, so the page does not ask.
set_box use 0 tsUs
sleep 2
shot touchoff
finger 950,420 60 up
shot touchoff2
say "same touchoff touchoff2 720 220 1140 640 0"
case "$(touched)" in
	*"touch screens off"*) ok "touch page: off" ;;
	*) fail "touch page: off: $(touched)" ;;
esac
set_box use 1 tsUs
set_box circle 1 tsCi
sleep 2
finger 950,420 60 up
shot touchon
say "differs touchoff2 touchon 720 220 1140 640 150"
hey Settings quit > /dev/null 2>&1
sleep 3
/boot/system/preferences/Settings --page display > /dev/null 2>&1 &
sleep 8

# 11. At 125 % the finger still lands where it is: the same place in the window
# is the same line, and a window follows the finger.
hey Settings dscl of View display of Window 0 with "scale=float(1.25)" \
	>> "$out/notes.txt" 2>&1
sleep 5
hey Settings quit > /dev/null 2>&1
sleep 3
hey StyledEdit set Frame of Window 1 to "BRect(100,100,760,500)" > /dev/null
sleep 2
finger 375,250 60 up
set -- $(selection)
scaled=$((${1:-0} / 20))
[ "$scaled" = "$now" ] && ok "125 %: line $scaled" \
	|| fail "125 %: line '$scaled' instead of '$now'"
set -- $(frame)
x=$1
finger 200,105 40 ">325,105,400" 100 up
set -- $(frame)
dx=$((${1:-0} - ${x:-0}))
[ $dx -ge 97 ] && [ $dx -le 103 ] && ok "125 %: the window moved $dx" \
	|| fail "125 %: the window moved $dx instead of 100"
shot scaled
hey StyledEdit quit > /dev/null 2>&1 &

sync
sleep 2
say done
