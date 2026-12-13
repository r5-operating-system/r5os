#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for #3597 (Haiku #19567): in an open panel, a rectangle drawn
# over files enables Open at once; in an open panel that takes one file, a
# rectangle selects nothing. The guest side, run as the signed-in person
# from the UserBootscript:
#
#   TRTEST_GUEST=scripts/tracker-filepanel-rect-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# The panels come from /bin/filepanel, which prints the chosen paths when
# Open is pressed. The drags go to the host as "down X Y", "move X Y" and
# "up X Y" lines on the serial port. Every result is one line
# "trtest: 3597 PASS|FAIL|INFO <what>" on the serial port and in
# OUT/notes.txt; "trtest: shot <name>" asks for a screendump.

# Under the harness PATH is a shell variable but not exported.
PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
h=/boot/home/users/user
out=$h/trtest-out
dir=$h/rect-test
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
shot() { sleep 3; say "shot $1"; sleep 4; }
result() { say "$*"; note "$*"; }
pass() { result "3597 PASS $1"; }
fail() { result "3597 FAIL $1"; }
info() { result "3597 INFO $1"; }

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
glide() {
	k=1
	while [ $k -le "$5" ]; do
		say "move $(($1 + ($3 - $1) * k / $5)) $(($2 + ($4 - $2) * k / $5))"
		sleep 0.4
		k=$((k + 1))
	done
}

FP=application/x-vnd.mmu_man.filepanel

# open_panel TAG [OPTIONS]: a filepanel on $dir that takes files, its
# chosen paths in $out/TAG.txt; sets w (window), pl pt pr pb (the file
# list on the screen) and bx by (the middle of Open)
open_panel() {
	tag=$1; shift
	hh $FP quit > /dev/null 2>&1
	sleep 1
	rm -f "$out/$tag.txt"
	/bin/filepanel -k f -d "$dir" -t "rect $tag" "$@" > "$out/$tag.txt" \
		2>> "$out/notes.txt" &
	w=""; k=0
	while [ $k -lt 15 ]; do
		w=$(win_of $FP "default button") && break
		sleep 1; k=$((k + 1))
	done
	[ -z "$w" ] && return 1
	sleep 2
	set -- $(view_at $FP "$w" PoseView)
	[ -z "$4" ] && return 1
	pl=$1; pt=$2; pr=$3; pb=$4
	set -- $(view_at $FP "$w" "default button")
	[ -z "$4" ] && return 1
	bx=$((($1 + $3) / 2)); by=$((($2 + $4) / 2))
	note "$tag: window $w, list $pl $pt $pr $pb, Open at $bx $by"
	return 0
}
open_enabled() {
	hh -o $FP get Enabled of View "default button" of Window "$w" 2> /dev/null \
		| head -1
}
# rectangle: from the empty space under the four files up over all of
# them (the list starts with its column titles, about 20 pixels)
rectangle() {
	x1=$((pl + (pr - pl) * 2 / 3)); y1=$((pb - 30))
	x2=$((pl + 20)); y2=$((pt + 30))
	say "down $x1 $y1"
	sleep 0.5
	glide $x1 $y1 $x2 $y2 10
	sleep 0.5
	say "up $x2 $y2"
	sleep 2
}

say start
n=0
while [ $n -lt 40 ] && ! hh application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"
shot rect-desktop

rm -rf "$dir"
mkdir -p "$dir"
for f in alpha bravo charlie delta; do
	echo "$f" > "$dir/$f.txt"
	mimeset -f "$dir/$f.txt"
done

# 1. an open panel for many files: a rectangle enables Open at once
if ! open_panel multi; then
	fail "the open panel did not open (multiple files)"
else
	note "multi: Open before the rectangle: $(open_enabled)"
	rectangle
	e=$(open_enabled)
	shot rect-multi
	if [ "$e" = true ]; then
		pass "a rectangle over files enables Open at once"
	else
		fail "Open is '$e' after a rectangle over the files"
	fi
	say "click $bx $by"
	sleep 3
	got=$(grep -c "$dir/" "$out/multi.txt" 2> /dev/null)
	note "multi: chosen: $(tr '\n' ' ' < "$out/multi.txt" 2> /dev/null)"
	if [ "${got:-0}" -ge 2 ]; then
		pass "Open hands over the $got files in the rectangle"
	else
		fail "Open handed over ${got:-0} files, not the ones in the rectangle"
	fi
fi

# 2. an open panel for one file: a rectangle selects nothing, a click one
if ! open_panel single --single; then
	fail "the open panel did not open (one file)"
else
	rectangle
	e=$(open_enabled)
	shot rect-single
	if [ "$e" = false ]; then
		pass "a rectangle selects nothing where only one file may be chosen"
	else
		fail "Open is '$e' after a rectangle in a one-file panel"
		say "click $bx $by"
		sleep 3
		note "single: chosen: $(tr '\n' ' ' < "$out/single.txt" 2> /dev/null)"
	fi
	if [ "$e" = false ]; then
		# a click on the first file still selects it
		say "click $((pl + 40)) $((pt + 30))"
		sleep 2
		e=$(open_enabled)
		[ "$e" = true ] && pass "a click selects one file and enables Open" \
			|| info "Open is '$e' after a click on a file (the click may have missed)"
	fi
fi

hh $FP quit > /dev/null 2>&1
rm -rf "$dir"
say done
