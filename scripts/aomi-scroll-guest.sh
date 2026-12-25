#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check that a page scrolls in Aomi, with the keys and the wheel, and
# the overlay scroll bar, and what the engine logged. The guest side, run as the
# signed-in person from the UserBootscript:
#
#   TRTEST_GUEST=scripts/aomi-scroll-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# The page is made here: 200 numbered lines, and a script that writes
# window.scrollY into the title every 200 ms ("y=123"), so the window title
# says how far the page is scrolled. Real input goes to the host as a line
# on the serial port, which it sends with QEMU's tablet and keyboard:
# "move X Y", "click X Y", "drag X1 Y1 X2 Y2", "key QCODE", "hold QCODE
# down|up", "wheel X Y N" (N notches, positive is down). Every result is one line
# "trtest: <pr> PASS|FAIL|INFO <what>" on the serial port and in
# OUT/notes.txt; "trtest: shot <name>" asks for a screendump.
#
# A real site instead of the test page: put its address in a file named
# aomi-scroll-url and plant it with TRTEST_EXTRA, for example
#
#   echo https://www.haiku-os.org/ > generated/aomi-scroll-url
#   TRTEST_EXTRA=generated/aomi-scroll-url TRTEST_GUEST=scripts/aomi-scroll-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# The site's title cannot say how far it scrolled, so this reads the engine's
# "r5-servo scroll" lines (r5servo 0.9.0-5, R5_SERVO_DEBUG): window.scrollX,
# scrollY, the document's scrollWidth and scrollHeight, innerWidth and
# innerHeight. A site whose document is no taller than the window scrolls
# inside an element, which window.scrollY does not show; the shots do.

# Under the harness PATH is a shell variable but not exported, so timeout
# and every other child that searches PATH found nothing. Exported here;
# commands under timeout also use their full path.
PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
pr=5428
out=/boot/home/users/user/trtest-out
h=/boot/home/users/user
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
shot() { sleep 2; say "shot $1"; sleep 4; }
result() { say "$*"; note "$*"; }
pass() { result "$pr PASS $1"; }
fail() { result "$pr FAIL $1"; }
info() { result "$pr INFO $1"; }

hh() { timeout 5 /bin/hey "$@"; }
sig=application/x-vnd.R5-Aomi
# frame SPECIFIER...: "left top right bottom" in whole pixels, in the
# coordinates of the parent (the screen for a window)
frame() {
	hh "$sig" get Frame of "$@" 2> /dev/null \
		| sed -n 's/.*BRect(\([^)]*\)).*/\1/p' | tr -d ',' \
		| sed 's/[a-z]*://g; s/[.][0-9]*//g' | head -1
}
windows() {
	n=$(hh -o "$sig" count Window 2> /dev/null | head -1)
	case "$n" in ''|*[!0-9]*) echo 0;; *) echo "$n";; esac
}
# win_of VIEWNAME: the index of the window that has that view
win_of() {
	c=$(windows); i=0
	while [ "$i" -lt "$c" ]; do
		hh -s "$sig" get Frame of View "$1" of Window $i > /dev/null 2>&1 \
			&& { echo $i; return 0; }
		i=$((i + 1))
	done
	return 1
}
# scrolled: the page's scrollY from the window title ("y=123 – Aomi"), or
# "none" while the title does not say it yet
scrolled() {
	t=$(hh -o "$sig" get Title of Window "$w" 2> /dev/null | head -1)
	y=$(echo "$t" | sed -n 's/^y=\([0-9][0-9]*\).*/\1/p')
	echo "${y:-none}"
}
# settle: wait for the title to stop changing (a smooth scroll ends)
settle() {
	last=x; k=0
	while [ $k -lt 10 ]; do
		sleep 1
		now=$(scrolled)
		[ "$now" = "$last" ] && break
		last=$now; k=$((k + 1))
	done
	scrolled
}

say start
sleep 5
# Which r5servo the image has: R5_EV_SCROLL needs 0.9.0-5 or later. On
# 16 Dec 2026 a test image still had 0.9.0-4 (the old pin) and the bars
# were blamed on the engine.
servo_pkg=$(ls /boot/system/packages 2> /dev/null | grep '^r5servo-' | head -1)
info "engine package: ${servo_pkg:-none}"

# --- A real site (aomi-scroll-url) -------------------------------------
# lastscroll FIELD: from the last "r5-servo scroll PTR sx sy sw sh iw ih"
# line, 1 is scrollX ... 6 innerHeight; "none" before the first line
lastscroll() {
	v=$(grep 'r5-servo scroll ' "$out/aomi.txt" 2> /dev/null | tail -1 \
		| awk -v f="$1" '{ print int($(f + 3)) }')
	echo "${v:-none}"
}
# sitesettle: wait for scrollY to stop changing
sitesettle() {
	last=x; k=0
	while [ $k -lt 10 ]; do
		sleep 1
		now=$(lastscroll 2)
		[ "$now" = "$last" ] && break
		last=$now; k=$((k + 1))
	done
	lastscroll 2
}
handled() { grep -c 'r5-servo wheel-handled' "$out/aomi.txt" 2> /dev/null; }
# answers N: what the page did with the wheel events after the first N
# answers ("3x none, 1x DefaultPrevented")
answers() {
	grep 'r5-servo wheel-handled' "$out/aomi.txt" 2> /dev/null \
		| tail -n +$(($1 + 1)) | awk '{ print $4 }' | sort | uniq -c \
		| awk '{ printf "%s%dx %s", (NR > 1 ? ", " : ""), $1, $2 }'
}
if [ -f "$h/aomi-scroll-url" ]; then
	url=$(head -1 "$h/aomi-scroll-url" | tr -d '\r')
	export R5_SERVO_DEBUG=1
	export AOMI_LOG=$out/aomi-events.log
	rm -f "$AOMI_LOG"
	/boot/system/apps/Aomi "$url" > "$out/aomi.txt" 2>&1 &
	k=0; w=
	while [ $k -lt 120 ]; do
		w=$(win_of pages) && [ "$(lastscroll 2)" != none ] && break
		sleep 1; k=$((k + 1))
	done
	if [ -z "$w" ]; then
		fail "Aomi did not open $url"
		shot no-site
		say done
		exit 0
	fi
	# Let the site finish loading (fonts, pictures, its own scripts).
	sleep 15
	hh "$sig" set Active of Window "$w" to true > /dev/null 2>&1
	sleep 2
	set -- $(frame Window "$w")
	wl=$1; wt=$2
	set -- $(frame View pages of Window "$w")
	pl=$((wl + $1)); pt=$((wt + $2)); pr_=$((wl + $3)); pb=$((wt + $4))
	cx=$(((pl + pr_) / 2)); cy=$(((pt + pb) / 2))
	note "site $url; window $w at $wl,$wt; page $pl,$pt to $pr_,$pb"
	shot site-top
	if [ "$(lastscroll 2)" = none ]; then
		info "the engine sends no scroll position (${servo_pkg:-no r5servo}; it needs 0.9.0-5): only the shots tell"
	else
		info "document $(lastscroll 3)x$(lastscroll 4), window $(lastscroll 5)x$(lastscroll 6)"
		if [ "$(lastscroll 4)" -le "$(lastscroll 6)" ]; then
			info "the document is no taller than the window: the site scrolls inside an element (scrollY stays 0; compare the shots)"
		fi
	fi
	y0=$(sitesettle)
	info "start at y=$y0"

	# The wheel over the middle of the page, no click (a click may follow a
	# link).
	n0=$(handled)
	say "move $cx $cy"
	sleep 1
	say "wheel $cx $cy 5"
	y1=$(sitesettle)
	shot site-wheel-down
	a=$(answers "$n0")
	if [ "$y1" != none ] && [ "$y0" != none ] && [ "$y1" -gt "$y0" ]; then
		pass "the wheel scrolls $url down ($y0 -> $y1; page answered: ${a:-nothing})"
	else
		fail "the wheel does not scroll $url down ($y0 -> $y1; page answered: ${a:-nothing})"
	fi
	n0=$(handled)
	say "wheel $cx $cy -5"
	y2=$(sitesettle)
	shot site-wheel-up
	a=$(answers "$n0")
	if [ "$y2" != none ] && [ "$y1" != none ] && [ "$y2" -lt "$y1" ]; then
		pass "the wheel scrolls $url up ($y1 -> $y2; page answered: ${a:-nothing})"
	else
		fail "the wheel does not scroll $url up ($y1 -> $y2; page answered: ${a:-nothing})"
	fi

	# The keys need the page focused: a click 3 pixels inside its left edge,
	# usually the body's margin.
	say "click $((pl + 3)) $cy"
	sleep 2
	y3=$(sitesettle)
	say "key pgdn"
	y4=$(sitesettle)
	shot site-pgdn
	if [ "$y4" != none ] && [ "$y3" != none ] && [ "$y4" -gt "$y3" ]; then
		pass "Page Down scrolls $url ($y3 -> $y4)"
	else
		fail "Page Down does not scroll $url ($y3 -> $y4; the click may not have focused the page)"
	fi
	say "key home"
	sitesettle > /dev/null

	note "engine: $(grep -c 'r5-servo wheel ' "$out/aomi.txt") wheel events sent," \
		"$(handled) answered, $(grep -c 'r5-servo scroll ' "$out/aomi.txt") scroll positions"
	grep 'r5-servo scroll ' "$out/aomi.txt" | tail -3 >> "$out/notes.txt"
	hh "$sig" quit > /dev/null 2>&1
	sleep 2
	say done
	exit 0
fi

page=$h/scroll-test.html
{
	echo '<!DOCTYPE html><html><head><meta charset="utf-8"><title>y=0</title>'
	echo '<style>body{font:16px sans-serif;margin:8px}p{margin:0;height:24px}</style>'
	echo '</head><body>'
	n=1
	while [ $n -le 200 ]; do
		echo "<p>Line $n</p>"
		n=$((n + 1))
	done
	echo '<script>setInterval(function () {'
	echo ' document.title = "y=" + Math.round(window.scrollY); }, 200);</script>'
	echo '</body></html>'
} > "$page"

export R5_SERVO_DEBUG=1
export AOMI_LOG=$out/aomi-events.log
rm -f "$AOMI_LOG"
/boot/system/apps/Aomi "file://$page" > "$out/aomi.txt" 2>&1 &

k=0
while [ $k -lt 120 ]; do
	w=$(win_of pages) && [ "$(scrolled)" != none ] && break
	sleep 1; k=$((k + 1))
done
if [ -z "$w" ] || [ "$(scrolled)" = none ]; then
	fail "Aomi did not show the test page (title $(hh -o "$sig" get Title of Window 0 2> /dev/null | head -1))"
	shot no-page
	say done
	exit 0
fi
hh "$sig" set Active of Window "$w" to true > /dev/null 2>&1
sleep 3

set -- $(frame Window "$w")
wl=$1; wt=$2
set -- $(frame View pages of Window "$w")
pl=$((wl + $1)); pt=$((wt + $2)); pr_=$((wl + $3)); pb=$((wt + $4))
cx=$(((pl + pr_) / 2 - 40)); cy=$(((pt + pb) / 2))
note "window $w at $wl,$wt; page $pl,$pt to $pr_,$pb"
shot top

# The page gets the keys after a click into it (a line, not a link).
say "click $cx $cy"
sleep 2
y0=$(settle)
info "start at y=$y0"

# 1. The keys: Page Down twice, then End and Home.
say "key pgdn"; sleep 1; say "key pgdn"
y1=$(settle)
if [ "$y1" != none ] && [ "$y1" -gt "$y0" ]; then
	pass "Page Down scrolls the page ($y0 -> $y1)"
else
	fail "Page Down does not scroll the page ($y0 -> $y1)"
fi
shot keys
say "key end"
ye=$(settle)
if [ "$ye" != none ] && [ "$ye" -gt "$y1" ]; then
	pass "End goes to the end ($ye)"
else
	fail "End does not go to the end ($y1 -> $ye)"
fi
say "key home"
yh=$(settle)
if [ "$yh" = 0 ]; then
	pass "Home goes back to the top"
else
	fail "Home does not go back to the top ($ye -> $yh)"
fi
say "key down"
yd=$(settle)
if [ "$yd" != none ] && [ "$yd" -gt "$yh" ]; then
	pass "Down arrow scrolls ($yh -> $yd)"
else
	fail "Down arrow does not scroll ($yh -> $yd)"
fi

# 2. The wheel: five notches down over the page.
say "wheel $cx $cy 5"
yw=$(settle)
if [ "$yw" != none ] && [ "$yw" -gt "$yd" ]; then
	pass "the wheel scrolls the page ($yd -> $yw)"
else
	fail "the wheel does not scroll the page ($yd -> $yw)"
fi
shot wheel
say "wheel $cx $cy -5"
yu=$(settle)
if [ "$yu" != none ] && [ "$yu" -lt "$yw" ]; then
	pass "the wheel scrolls back up ($yw -> $yu)"
else
	fail "the wheel does not scroll back up ($yw -> $yu)"
fi

# 3. The overlay scroll bar (libr5ui BOverlayScrollBar). It is drawn by
# the page view, not a view of its own, so it is checked by what it does:
# a click on its track pages down, a drag of its knob scrolls, Shift and a
# click jumps. It needs r5servo 0.9.0-5 (R5_EV_SCROLL); with an older
# library there is no bar and these are INFO.
if ! grep -q 'r5-servo scroll ' "$out/aomi.txt"; then
	info "the engine sends no scroll position (${servo_pkg:-no r5servo}; it needs 0.9.0-5): no scroll bar to check"
else
	ex=$((pr_ - 5))
	# shown after the wheel, faded two seconds later (look at the shots)
	say "wheel $cx $cy 2"
	sleep 1
	say "shot bar-shown"; sleep 3
	sleep 2
	say "shot bar-faded"; sleep 3
	info "shots bar-shown and bar-faded: the thin bar, then none"

	say "key home"
	y0=$(settle)
	say "move $ex $((pb - 40))"
	sleep 1
	say "shot bar-wide"; sleep 3
	say "click $ex $((pb - 40))"
	yt=$(settle)
	if [ "$yt" != none ] && [ "$y0" != none ] && [ "$yt" -gt "$y0" ]; then
		pass "a click on the scroll bar's track pages down ($y0 -> $yt)"
	else
		fail "a click on the scroll bar's track does not page down ($y0 -> $yt)"
	fi

	say "key home"
	y0=$(settle)
	say "move $ex $((pt + 12))"
	sleep 1
	say "drag $ex $((pt + 12)) $ex $((pb - 30))"
	yb=$(settle)
	shot bar-dragged
	if [ "$yb" != none ] && [ "$y0" != none ] && [ "$yb" -gt "$y1" ]; then
		pass "dragging the scroll bar's knob scrolls the page ($y0 -> $yb)"
	else
		fail "dragging the scroll bar's knob does not scroll the page ($y0 -> $yb)"
	fi

	say "key home"
	y0=$(settle)
	say "move $ex $(((pt + pb) / 2))"
	sleep 1
	say "hold shift down"
	say "click $ex $(((pt + pb) / 2))"
	sleep 1
	say "hold shift up"
	yj=$(settle)
	if [ "$yj" != none ] && [ "$ye" != none ] && [ "$yj" -gt "$y1" ] \
		&& [ "$yj" -lt "$ye" ]; then
		pass "Shift and a click on the track jumps to the middle ($yj of $ye)"
	else
		fail "Shift and a click on the track does not jump to the middle ($y0 -> $yj, end $ye)"
	fi
fi

# What the engine saw (R5_SERVO_DEBUG): wheel events, what the page did
# with them, and the scroll positions it reported.
note "engine: $(grep -c 'r5-servo wheel ' "$out/aomi.txt") wheel events," \
	"$(grep -c 'r5-servo wheel-handled' "$out/aomi.txt") answered," \
	"$(grep -c 'r5-servo scroll ' "$out/aomi.txt") scroll reports"
grep 'r5-servo wheel-handled' "$out/aomi.txt" | sort | uniq -c | head -5 \
	| while read line; do note "  $line"; done
grep 'r5-servo scroll ' "$out/aomi.txt" | tail -3 \
	| while read line; do note "  $line"; done

hh "$sig" quit > /dev/null 2>&1
sleep 2
say done
