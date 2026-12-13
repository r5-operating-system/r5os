#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for #3135 (Haiku #18452): the application list of "Open with"
# has the colors of every other file list, not the tool tip colors. The
# guest side, run as the signed-in person from the UserBootscript:
#
#   TRTEST_GUEST=scripts/tracker-openwith-colors-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# hey cannot read a view's colors, so the colors are judged on the
# screendump openwith-colors.png: the Tracker window and the Open with
# window stand side by side, and their file lists must have the same
# background. Every result is one line "trtest: 3135 PASS|FAIL|INFO <what>"
# on the serial port and in OUT/notes.txt.

# Under the harness PATH is a shell variable but not exported.
PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
h=/boot/home/users/user
out=$h/trtest-out
dir=$h/openwith-test
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
shot() { sleep 3; say "shot $1"; sleep 4; }
result() { say "$*"; note "$*"; }
pass() { result "3135 PASS $1"; }
fail() { result "3135 FAIL $1"; }
info() { result "3135 INFO $1"; }

hh() { timeout 5 /bin/hey "$@"; }
windows() {
	n=$(hh -o "$1" count Window 2> /dev/null | head -1)
	case "$n" in ''|*[!0-9]*) echo 0;; *) echo "$n";; esac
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
wait_like() {
	k=0
	while [ $k -lt "$3" ]; do
		window_like "$1" "$2" && return 0
		sleep 1; k=$((k + 1))
	done
	return 1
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

rm -rf "$dir"
mkdir -p "$dir"
echo "open with" > "$dir/note.txt"
mimeset -f "$dir/note.txt"

/bin/open "$dir"
w=$(wait_like $TR openwith-test 15)
if [ -z "$w" ]; then
	fail "the Tracker window of $dir did not open"
	say done
	exit 0
fi
sleep 2
hh $TR set Frame of Window "$w" to "BRect(20,60,420,420)" > /dev/null 2>&1
hh $TR set Selection of Poses of Window "$w" to "file=$dir/note.txt" \
	> /dev/null 2>&1
s=$(hh -o $TR count Selection of Poses of Window "$w" 2> /dev/null | head -1)
note "selected in the Tracker window: '$s'"
# Open with... is Command+Control+O in a Tracker window (Command is Alt
# under QEMU). Click the window tab first so the window is in front with
# its selection; a click on the list would change the selection.
hh $TR set Active of Window "$w" to true > /dev/null 2>&1
say "click 60 48"
sleep 2
# The scripting selection above selected nothing in QEMU (round 12), so
# select the file the way a person does: type the start of its name
# (Tracker's type-ahead selection, in every view mode).
for k in n o t e; do say "key $k"; sleep 1; done
sleep 2
s=$(hh -o $TR count Selection of Poses of Window "$w" 2> /dev/null | head -1)
note "selected before the keys: '$s'"
say "keys alt ctrl o"
ow=$(wait_like $TR "with:" 10)
if [ -z "$ow" ]; then
	# the only file in the folder: Down selects it when nothing is
	note "no window after type-ahead, trying Down then the keys again"
	say "key down"; sleep 2
	say "keys alt ctrl o"
	ow=$(wait_like $TR "with:" 10)
fi
if [ -z "$ow" ]; then
	# kOpenSelectionWith is handled by the pose view, not the window
	note "no window after the keys, sending 'Tosu' to the pose view"
	hh $TR 'Tosu' View PoseView of Window "$w" > /dev/null 2>&1
	ow=$(wait_like $TR "with:" 10)
fi
if [ -z "$ow" ]; then
	fail "the Open with window did not open"
else
	pass "the Open with window opens"
	hh $TR set Frame of Window "$ow" to "BRect(450,60,950,420)" \
		> /dev/null 2>&1
	sleep 2
	a=$(hh -o $TR count Entry of Poses of Window "$ow" 2> /dev/null | head -1)
	info "the Open with list shows '$a' applications"
	# the Tracker window in front too, so both lists are on the picture
	hh $TR set Active of Window "$w" to true > /dev/null 2>&1
	shot openwith-colors
	info "compare the list backgrounds in openwith-colors.png: left is the Tracker window, right the Open with window; they must match (no tool tip color)"
	hh $TR quit Window "$ow" > /dev/null 2>&1
fi
hh $TR quit Window "$w" > /dev/null 2>&1
rm -rf "$dir"
say done
