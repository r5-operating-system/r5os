#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for DiskProbe: the zoom button fits the window to the data,
# instead of making it as wide as the screen (R5 #2706, Haiku #17343). The
# guest side, run as the signed-in person from the UserBootscript:
#
#   TRTEST_GUEST=scripts/diskprobe-zoom-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# The DiskProbe window is found by its "dataView" view; the zoom button is
# sent as B_ZOOM. Every result is one line "trtest: <pr> PASS|FAIL|INFO
# <what>" on the serial port and in OUT/notes.txt; "trtest: shot <name>"
# asks for a screendump.

# Under the harness PATH is a shell variable but not exported, so timeout
# and every other child that searches PATH found nothing. Exported here;
# commands under timeout also use their full path.
PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
out=/boot/home/users/user/trtest-out
h=/boot/home/users/user
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
shot() { sleep 3; say "shot $1"; sleep 4; }
result() { say "$*"; note "$*"; }
pass() { result "$1 PASS $2"; }
fail() { result "$1 FAIL $2"; }
info() { result "$1 INFO $2"; }
oneline() { tr '\n' ' ' | tr -s ' '; }

# hh is hey with a time limit: a window whose thread waits in a synchronous
# BAlert::Go() never answers a scripting message, and hey has no time limit
# of its own. hey -o prints only the value of a number, string or bool. A
# named value needs its type (which=int32(2)), or hey sends it as a string;
# a value of digits only is an int32, so a text field gets "7 ", not "7".
hh() { timeout 5 /bin/hey "$@"; }
# frame SIGNATURE SPECIFIER...: "left top right bottom" in whole pixels, in
# the coordinates of the parent (the screen for a window)
frame() {
	sig=$1; shift
	hh "$sig" get Frame of "$@" 2> /dev/null \
		| sed -n 's/.*BRect(\([^)]*\)).*/\1/p' | tr -d ',' \
		| sed 's/[a-z]*://g; s/[.][0-9]*//g' | head -1
}
running() { hh -s "$1" count Window > /dev/null 2>&1; }
windows() {
	n=$(hh -o "$1" count Window 2> /dev/null | head -1)
	case "$n" in ''|*[!0-9]*) echo 0;; *) echo "$n";; esac
}
# visible SIGNATURE: how many of its windows are shown (tool tips count)
visible() {
	c=$(windows "$1"); i=0; v=0
	while [ "$i" -lt "$c" ]; do
		[ "$(hh -o "$1" get Hidden of Window $i 2> /dev/null)" = false ] \
			&& v=$((v + 1))
		i=$((i + 1))
	done
	echo $v
}
# window SIGNATURE TITLE: the index of the first window with that title
window() {
	c=$(windows "$1"); i=0
	while [ "$i" -lt "$c" ]; do
		t=$(hh -o "$1" get Title of Window $i 2> /dev/null | head -1)
		[ "$t" = "$2" ] && { echo $i; return 0; }
		i=$((i + 1))
	done
	return 1
}
wait_window() {
	k=0
	while [ $k -lt "$3" ]; do
		window "$1" "$2" && return 0
		sleep 1; k=$((k + 1))
	done
	return 1
}
answer() {
	timeout 10 /bin/hey "$1" 'ALTB' Window "$2" with which="int32($3)" \
		> /dev/null 2>&1 &
	sleep 3
}
quit_app() { hh "$1" quit > /dev/null 2>&1; sleep 2; }
activate() { hh "$1" set Active of Window "${2:-0}" to true > /dev/null 2>&1; sleep 1; }
# win_of SIGNATURE VIEWNAME: the index of the window that has that view.
# Run 1: "Window 0" was not the document window in StyledEdit, FileTypes or
# Backgrounds ("Cannot find view"), so no window is taken by its index.
win_of() {
	c=$(windows "$1"); i=0
	while [ "$i" -lt "$c" ]; do
		hh -s "$1" get Frame of View "$2" of Window $i > /dev/null 2>&1 \
			&& { echo $i; return 0; }
		i=$((i + 1))
	done
	return 1
}
# dump_windows SIGNATURE LABEL: every window's title, whether it is hidden
# and the names of its top views, in the notes
dump_windows() {
	c=$(windows "$1"); i=0
	while [ "$i" -lt "$c" ]; do
		t=$(hh -o "$1" get Title of Window $i 2>&1 | head -1)
		hd=$(hh -o "$1" get Hidden of Window $i 2>&1 | head -1)
		k=$(hh -o "$1" count View of Window $i 2>&1 | head -1)
		case "$k" in ''|*[!0-9]*) k=0;; esac
		names=""; j=0
		while [ $j -lt "$k" ] && [ $j -lt 12 ]; do
			names="$names [$(hh -o "$1" get InternalName of View $j of \
				Window $i 2>&1 | head -1)]"
			j=$((j + 1))
		done
		note "$2 window $i '$t' hidden=$hd views:$names"
		i=$((i + 1))
	done
}
# window_like SIGNATURE TEXT: the first window whose title contains TEXT
window_like() {
	c=$(windows "$1"); i=0
	while [ "$i" -lt "$c" ]; do
		t=$(hh -o "$1" get Title of Window $i 2> /dev/null | head -1)
		case "$t" in *"$2"*) echo $i; return 0;; esac
		i=$((i + 1))
	done
	return 1
}
# view_at SIGNATURE WINDOW NAME: "left top right bottom" of the named view
# on the screen. The views are walked by index from the window's top view,
# adding up the frames (each is in its parent's coordinates).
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

DP=application/x-vnd.Haiku-DiskProbe
PR=2706
APPS=/boot/system/apps

# zoomed FILE NAME: open FILE, press the zoom button, print "width height"
zoomed() {
	quit_app $DP
	$APPS/DiskProbe "$1" > /dev/null 2>&1 &
	k=0; w=""
	while [ $k -lt 10 ] && ! w=$(win_of $DP dataView); do
		sleep 1; k=$((k + 1))
	done
	[ -z "$w" ] && return 1
	sleep 2
	hh $DP set Frame of Window $w to "BRect(80,80,500,400)" > /dev/null 2>&1
	sleep 1
	hh $DP '_WZM' Window $w > /dev/null 2>&1     # B_ZOOM
	sleep 2
	shot $PR-$2
	set -- $(frame $DP Window $w)
	[ -z "$4" ] && return 1
	echo "$(($3 - $1)) $(($4 - $2))"
}

say start
n=0
while [ $n -lt 40 ] && ! hh application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"

set -- $(timeout 10 /bin/screenmode 2>&1 | tr -c '0-9\n' ' ' | head -1)
sw=${1:-1024}; sh=${2:-768}
note "$PR screen: $sw x $sh ($(timeout 10 /bin/screenmode 2>&1 | head -1))"

small=$h/trtest-diskprobe-small
printf 'R5 DiskProbe zoom check\n' > $small
s=$(zoomed $small small)
big=$(ls -S /boot/system/lib/libbe.so* 2> /dev/null | head -1)
b=$(zoomed "$big" big)
dump_windows $DP $PR
note "$PR zoomed sizes: small file '$s', big file '$b' ($big)"
quit_app $DP

if [ -z "$s" ] || [ -z "$b" ]; then
	fail $PR "no DiskProbe window or frame ('$s', '$b')"
else
	set -- $s; s_w=$1; s_h=$2
	set -- $b; b_w=$1; b_h=$2
	[ $s_w -lt $((sw - 150)) ] && [ $s_w -ge 300 ] \
		&& pass $PR "a small file zooms to $s_w wide, not the screen ($sw)" \
		|| fail $PR "a small file zooms to $s_w wide on a $sw screen"
	[ $s_h -lt $((sh - 150)) ] \
		&& pass $PR "and $s_h high, the height of its data" \
		|| fail $PR "a small file zooms to $s_h high on a $sh screen"
	[ $b_w -eq $s_w ] 2> /dev/null \
		&& pass $PR "a big file zooms to the same width ($b_w)" \
		|| info $PR "a big file zooms to $b_w wide (small: $s_w)"
	[ $b_h -gt $((sh / 2)) ] \
		&& pass $PR "a big file zooms to most of the screen height ($b_h)" \
		|| fail $PR "a big file zooms to only $b_h high on a $sh screen"
fi

note "end $(date)"
timeout 60 /bin/sync; sleep 5
say done
