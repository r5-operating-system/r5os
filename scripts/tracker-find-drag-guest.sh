#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for #3712 (Haiku #19834): a right-drag of the query icon from
# the Find panel to the Desktop asks "Create a Query" or "Create a Query
# template", also after an earlier drag with the left button. The guest
# side, run as the signed-in person from the UserBootscript:
#
#   TRTEST_GUEST=scripts/tracker-find-drag-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# The drags go to the host as lines on the serial port: "down X Y [right]",
# "move X Y", "up X Y [right]", "click X Y". Every result is one line
# "trtest: 3712 PASS|FAIL|INFO <what>" on the serial port and in
# OUT/notes.txt; "trtest: shot <name>" asks for a screendump.

# Under the harness PATH is a shell variable but not exported.
PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
h=/boot/home/users/user
out=$h/trtest-out
desk=$h/Desktop
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
shot() { sleep 3; say "shot $1"; sleep 4; }
result() { say "$*"; note "$*"; }
pass() { result "3712 PASS $1"; }
fail() { result "3712 FAIL $1"; }
info() { result "3712 INFO $1"; }

hh() { timeout 5 /bin/hey "$@"; }
frame() {
	sig=$1; shift
	hh "$sig" get Frame of "$@" 2> /dev/null \
		| sed -n 's/.*BRect(\([^)]*\)).*/\1/p' | tr -d ',' \
		| sed 's/[a-z]*://g; s/[.][0-9]*//g' | head -1
}
windows() {
	n=$(hh -o "$1" count Window 2> /dev/null | head -1)
	case "$n" in ''|*[!0-9]*) echo 0;; *) echo "$n";; esac
}
# win_of SIGNATURE VIEWNAME: the index of the window that has that view
win_of() {
	c=$(windows "$1"); i=0
	while [ "$i" -lt "$c" ]; do
		hh -s "$1" get Frame of View "$2" of Window $i > /dev/null 2>&1 \
			&& { echo $i; return 0; }
		i=$((i + 1))
	done
	return 1
}
# view_at SIGNATURE WINDOW NAME: "left top right bottom" of the named view
# on the screen, adding up the frames from the window's top view down
view_at() {
	vsig=$1; vwin=$2; vname=$3
	set -- $(frame "$vsig" Window "$vwin")
	[ -z "$4" ] && return 1
	vwl=$1; vwt=$2
	q=/tmp/trtest-views
	echo "Window $vwin|0|0" > $q
	steps=0
	while [ -s $q ] && [ $steps -lt 300 ]; do
		IFS='|' read -r vpath ox oy < $q
		sed -i '1d' $q
		c=$(hh -o "$vsig" count View of $vpath 2> /dev/null | head -1)
		case "$c" in ''|*[!0-9]*) c=0;; esac
		i=0
		while [ $i -lt "$c" ]; do
			steps=$((steps + 1))
			p="View $i of $vpath"
			set -- $(frame "$vsig" $p)
			if [ -n "$4" ]; then
				l=$((ox + $1)); t=$((oy + $2))
				nm=$(hh -o "$vsig" get InternalName of $p 2> /dev/null | head -1)
				if [ "$nm" = "$vname" ]; then
					echo "$((vwl + l)) $((vwt + t)) $((vwl + l + $3 - $1))" \
						"$((vwt + t + $4 - $2))"
					rm -f $q
					return 0
				fi
				echo "$p|$l|$t" >> $q
			fi
			i=$((i + 1))
		done
	done
	rm -f $q
	return 1
}
# glide X1 Y1 X2 Y2 STEPS: the pointer in STEPS moves, the button as it is
glide() {
	k=1
	while [ $k -le "$5" ]; do
		say "move $(($1 + ($3 - $1) * k / $5)) $(($2 + ($4 - $2) * k / $5))"
		sleep 0.4
		k=$((k + 1))
	done
}
# queries: the queries and query templates on the Desktop, one per line
queries() {
	for f in "$desk"/*; do
		[ -f "$f" ] || continue
		t=$(catattr BEOS:TYPE "$f" 2> /dev/null)
		case "$t" in
		*application/x-vnd.Be-query-template*) echo "template|$f";;
		*application/x-vnd.Be-query*) echo "query|$f";;
		esac
	done
}
count_queries() { queries | wc -l | tr -d ' '; }
# drag BUTTON: the query icon from the Find panel to the empty Desktop spot,
# with "left" or "right"
drag() {
	extra=""
	[ "$1" = right ] && extra=" right"
	say "down $ix $iy$extra"
	sleep 0.5
	glide $ix $iy $dx $dy 12
	sleep 0.5
	say "up $dx $dy$extra"
	sleep 4
}

TR=application/x-vnd.Be-TRAK

say start
n=0
while [ $n -lt 40 ] && ! hh application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"
shot find-desktop

# Desktop icons are placed where there is room; the drop spot must be free
# Desktop, so leave out what other runs planted there
note "Desktop before: $(ls "$desk" 2> /dev/null | tr '\n' ' ')"
before=$(count_queries)

hh $TR 'Tfnd' > /dev/null 2>&1
w=""
k=0
while [ $k -lt 15 ]; do
	w=$(win_of $TR saveHere) && break
	sleep 1; k=$((k + 1))
done
if [ -z "$w" ]; then
	fail "the Find window with the query icon did not open"
	say done
	exit 0
fi
set -- $(view_at $TR "$w" saveHere)
if [ -z "$4" ]; then
	fail "no screen place for the query icon"
	say done
	exit 0
fi
ix=$((($1 + $3) / 2)); iy=$((($2 + $4) / 2))
set -- $(frame $TR Window "$w")
# the drop spot: right of the Find window, at its middle height, or left
# of it when the window is near the right edge of a 1024-wide screen
dx=$(($3 + 160)); dy=$((($2 + $4) / 2))
[ $((dx + 80)) -gt 1024 ] && [ "$1" -ge 240 ] && dx=$(($1 - 160))
note "Find window $w at $*, icon at $ix $iy, drop at $dx $dy"
shot find-window

# 1. a drag with the left button saves a Query, without a menu
drag left
now=$(count_queries)
note "after the left drag: $(queries | tr '\n' ' ')"
if [ "$now" -eq $((before + 1)) ]; then
	pass "a left-drag saves a query on the Desktop without asking"
else
	fail "a left-drag made $((now - before)) queries, not 1"
	shot find-left-drag
	say "key esc"
	sleep 2
fi
before=$(count_queries)

# 2. a drag with the right button, after that left-drag, asks first: the
# popup opens at the drop spot, so no file exists until an item is picked
drag right
shot find-right-drag-menu
now=$(count_queries)
if [ "$now" -ne "$before" ]; then
	fail "the right-drag saved at once, without the Query or template menu"
	note "after the right drag: $(queries | tr '\n' ' ')"
else
	pass "the right-drag asks Query or Query template"
	# the second item, "Create a Query template", half an item below the
	# first one's lower edge (an item is 17 to 22 pixels at font 12)
	say "click $((dx + 40)) $((dy + 28))"
	sleep 4
	now=$(count_queries)
	got=$(queries | grep -c "^template|")
	note "after the right drag: $(queries | tr '\n' ' ')"
	if [ "$now" -eq $((before + 1)) ] && [ "$got" -ge 1 ]; then
		pass "picking Create a Query template saves a query template"
	elif [ "$now" -eq $((before + 1)) ]; then
		info "the menu saved a query, but not a template (click landed on another item)"
	else
		fail "picking from the menu saved $((now - before)) files"
		shot find-right-drag-after
		say "key esc"
		sleep 2
	fi
fi

# 3. once more with the right button: the menu stays for every drag
before=$(count_queries)
drag right
now=$(count_queries)
if [ "$now" -eq "$before" ]; then
	pass "a second right-drag asks again"
	say "key esc"
	sleep 2
	[ "$(count_queries)" -eq "$before" ] \
		&& pass "Escape in that menu saves nothing" \
		|| info "Escape in that menu still saved a file"
else
	fail "a second right-drag saved at once, without the menu"
fi

shot find-end
queries | while IFS='|' read -r t f; do rm -f "$f"; done
sleep 1
hh $TR quit Window "$w" > /dev/null 2>&1
say done
