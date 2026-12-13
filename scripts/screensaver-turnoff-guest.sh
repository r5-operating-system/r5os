#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for Haiku ticket 18459 (R5 #3140): in ScreenSaver, unticking
# "Turn off screen" is saved at once, not only when the window closes.
# The guest side, run as the signed-in person from the UserBootscript:
#
#   TRTEST_GUEST=scripts/screensaver-turnoff-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# The box is clicked with a real mouse ("click X Y" on the serial port, as
# in scripts/haiku-fixes-input-guest.sh). Where the box is greyed out (no
# DPMS on this screen) or the host does not move the mouse, the value is
# set with hey and the box's own message sent to the General page, which
# runs the same code. Every result is one line
# "trtest: 3140 PASS|FAIL|INFO <what>" on the serial port and in
# OUT/notes.txt.

# Under the harness PATH is a shell variable but not exported.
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
win_of() {
	c=$(windows "$1"); i=0
	while [ "$i" -lt "$c" ]; do
		hh -s "$1" get Frame of View "$2" of Window $i > /dev/null 2>&1 \
			&& { echo $i; return 0; }
		i=$((i + 1))
	done
	return 1
}
quit_app() { hh "$1" quit > /dev/null 2>&1; sleep 2; }
# view_at SIGNATURE WINDOW NAME: "left top right bottom" of the named view
# on the screen, from the window frame and the frames of its parents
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

SS=application/x-vnd.Haiku-ScreenSaver
PREFS=/boot/system/preferences
file=$h/config/settings/ScreenSaver_settings
mtime() { stat -c %Y "$file" 2> /dev/null || echo none; }
value() { hh -o $SS get Value of View "$1" of Window $w 2> /dev/null | head -1; }
# tick BOX WHAT VALUE: the value set with hey, then the box's message sent
# to the General page, as a click would
tick() {
	hh $SS set Value of View "$1" of Window $w to "$3" > /dev/null 2>&1
	hh $SS "$2" View General of Window $w > /dev/null 2>&1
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
note "id: $(id)"
shot ss-desktop                      # the host learns the screen size

quit_app $SS
$PREFS/ScreenSaver > /dev/null 2>&1 &
sleep 8
w=$(win_of $SS TurnOffScreenCheckBox)
if [ -z "$w" ]; then
	fail 3140 "ScreenSaver shows no TurnOffScreenCheckBox (General page)"
	say done
	exit 0
fi

# Screen saver on, "Turn off screen" on, as the ticket's first steps
[ "$(value EnableCheckBox)" = 1 ] || tick EnableCheckBox ESCH 1
[ "$(value TurnOffScreenCheckBox)" = 1 ] || tick TurnOffScreenCheckBox TUOF 1
enabled=$(hh -o $SS get Enabled of View TurnOffScreenCheckBox of Window $w \
	2> /dev/null | head -1)
info 3140 "screen saver $(value EnableCheckBox), turn off $(value \
TurnOffScreenCheckBox), box enabled '$enabled' (false: no DPMS here)"
shot 3140-turnoff-on
sleep 2
before=$(mtime)

# Untick "Turn off screen" and leave the window open
how=hey
if [ "$enabled" = true ] && set -- $(view_at $SS $w TurnOffScreenCheckBox) \
		&& [ -n "$4" ]; then
	say "click $(($1 + 8)) $((($2 + $4) / 2))"
	sleep 3
	[ "$(value TurnOffScreenCheckBox)" = 0 ] && how=mouse
fi
[ $how = hey ] && tick TurnOffScreenCheckBox TUOF 0
sleep 2
after=$(mtime)
note "3140 unticked by $how, value now $(value TurnOffScreenCheckBox)"
note "3140 settings file time before $before, after $after"
command -v message > /dev/null 2>&1 \
	&& note "3140 $(message "$file" 2>&1 | grep -i timeflags | head -1)"
shot 3140-turnoff-off

if [ "$(value TurnOffScreenCheckBox)" != 0 ]; then
	fail 3140 "the box could not be unticked ($how)"
elif [ "$after" != none ] && [ "$after" != "$before" ]; then
	pass 3140 "unticking Turn off screen ($how) saves the settings at once"
else
	fail 3140 "unticking Turn off screen ($how) did not save the settings"
fi

quit_app $SS
say done
