#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for MediaPlayer's "Resume?" question (R5 #2766, Haiku #17508):
# it shows on the workspace of the player window that opens the file, not
# on every workspace that has a MediaPlayer window.
# The guest side, run as the signed-in person from the UserBootscript:
#
#   TRTEST_GUEST=scripts/mediaplayer-workspace-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# No sound device is needed. Keys go to the host as "key"/"keys" lines on
# the serial port (Alt is the Command key; Alt+F2 shows workspace 2).
# Every result is one line "trtest: <pr> PASS|FAIL|INFO <what>" on the
# serial port and in OUT/notes.txt; "trtest: shot <name>" asks for a
# screendump.

# Under the harness PATH is a shell variable but not exported, so timeout
# found nothing. Exported here; commands under timeout use their full path.
PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
shot() { sleep 3; say "shot $1"; sleep 4; }
result() { say "$*"; note "$*"; }
pass() { result "$1 PASS $2"; }
fail() { result "$1 FAIL $2"; }
info() { result "$1 INFO $2"; }

# hey with a time limit: a window that waits in BAlert::Go() never answers
hh() { timeout 5 /bin/hey "$@"; }
# frame SIGNATURE SPECIFIER...: "left top right bottom" in whole pixels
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
quit_app() { hh "$1" quit > /dev/null 2>&1; sleep 2; }
activate() {
	hh "$1" set Active of Window "${2:-0}" to true > /dev/null 2>&1; sleep 1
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
answer() {
	timeout 10 /bin/hey "$1" 'ALTB' Window "$2" with which="int32($3)" \
		> /dev/null 2>&1 &
	sleep 3
}
workspaces() { hh -o $MP get Workspaces of Window "$1" 2> /dev/null | head -1; }
# go_to N: show workspace N (from 0). Round 11: "keys alt f2" did not switch
# (the player and the question both stayed on workspace 1), so the switch is
# made with activate_workspace() through r5-effects-test, and checked.
go_to() { r5-effects-test workspace "$1" > /dev/null 2>&1; sleep 2; }
# current_workspaces: the Workspaces of a new StyledEdit window, which opens
# on the workspace that is shown
SE=application/x-vnd.Haiku-StyledEdit
current_workspaces() {
	quit_app $SE
	/boot/system/apps/StyledEdit > /dev/null 2>&1 &
	sleep 4
	cw=$(hh -o $SE get Workspaces of Window 0 2> /dev/null | head -1)
	quit_app $SE
	echo "$cw"
}

MP=application/x-vnd.Haiku-MediaPlayer
APPS=/boot/system/apps
PR=5406
h=/boot/home/users/user

say start
n=0
while [ $n -lt 40 ] && ! hh application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"

# an 8 second, 8 kHz, 8 bit silent WAV
wav=$h/trtest-ws.wav
{ printf 'RIFF\044\372\000\000WAVEfmt \020\000\000\000\001\000\001\000'
	printf '\100\037\000\000\100\037\000\000\001\000\010\000data\000\372\000\000'
	head -c 64000 /dev/zero | tr '\000' '\200'; } > $wav

# 1. A player window on workspace 1, and Resume set to "ask every time"
quit_app $MP
$APPS/MediaPlayer > /dev/null 2>&1 &
sleep 8
w1=$(win_of $MP "seek slider") || w1=0
activate $MP $w1
say "keys alt comma"
sleep 4
sw=$(win_of $MP resume)
if [ -z "$sw" ]; then
	fail $PR "the settings window (view resume) did not open"
else
	hh $MP do MenuItem 1 of Menu 0 of View _mc_mb_ of View resume \
		of Window $sw > /dev/null 2>&1
	sleep 1
	rv=$(hh -o $MP get Value of View resume of Window $sw 2> /dev/null \
		| head -1)
	note "$PR resume setting: $rv (1 is ask every time)"
	[ "$rv" = 1 ] || fail $PR "Resume could not be set to ask every time ($rv)"
	hh $MP quit Window $sw > /dev/null 2>&1
	sleep 2
fi
# This empty window stays on workspace 1. The file opens in a second
# player window (MainApp::RefsReceived always makes a new one), created
# while workspace 2 is current.
info $PR "empty player window on workspaces $(workspaces $w1) (1 is expected)"

# 2. Workspace 2, then the file, with a saved position of 3 s (75 frames)
go_to 1
cur=$(current_workspaces)
if [ "$cur" != 2 ]; then
	note "$PR r5-effects-test did not show workspace 2 ($cur), trying Alt+F2"
	say "keys alt f2"
	sleep 3
	cur=$(current_workspaces)
fi
info $PR "a new window now opens on workspaces $cur (2 is workspace 2)"
[ "$cur" = 2 ] || fail $PR "could not switch to workspace 2 ($cur)"
addattr -t int64 Media:Frame 75 $wav
$APPS/MediaPlayer $wav > /dev/null 2>&1 &
k=0; aw=""
while [ $k -lt 8 ]; do
	aw=$(window $MP "Resume?") && break
	sleep 1; k=$((k + 1))
done
if [ -z "$aw" ]; then
	fail $PR "no Resume? question came up"
else
	# The new player window waits in BAlert::Go() and answers no hey, so
	# only the question is asked. It opened on workspace 2, the current one.
	aws=$(workspaces "$aw")
	info $PR "question workspaces $aws"
	shot resume-on-workspace-2
	# 2 is workspace 2 only; before the fix the question was app-modal and
	# on every workspace with a MediaPlayer window (3), or on 1
	if [ "$aws" = 2 ]; then
		pass $PR "the Resume? question is only on workspace 2, with its window"
	else
		fail $PR "the question is on workspaces $aws, not only on 2"
	fi
	go_to 0
	shot workspace-1-no-question
	go_to 1
	answer $MP "$aw" 1
	# answered, the new player window shows itself and answers hey again
	sleep 3
	pw=$(window $MP trtest-ws.wav)
	pws=""
	[ -n "$pw" ] && pws=$(workspaces "$pw")
	info $PR "the player window of the file is on workspaces '$pws'"
	if [ "$pws" = 2 ]; then
		pass $PR "the file opened in a player window on workspace 2"
	else
		fail $PR "the player window of the file is on '$pws', not on 2"
	fi
fi
quit_app $MP
go_to 0

note "end $(date)"
timeout 60 /bin/sync; sleep 5
say done
