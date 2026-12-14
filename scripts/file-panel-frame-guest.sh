#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for Haiku ticket 20412 (R5 #4012): an Open or Save panel whose
# saved frame is larger than the screen opens fully on the screen, title
# bar and buttons included. The guest side, run as the signed-in person
# from the UserBootscript:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_GUEST=scripts/file-panel-frame-guest.sh \
#   TRTEST_EXTRA=BIN/file_panel_frame_test \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# file_panel_frame_test (distro/tests/interface/file_panel_frame_test.cpp)
# writes a frame one and a half times the screen, starting in its middle,
# into the file panels' saved state (~/config/settings/Tracker/
# FilePanelSettings, attribute _trk/windframe), opens a Save panel and
# prints the panel's frame with its border and title bar. The frame is
# taken from the screen QEMU boots with, so no mode change is needed: the
# saved frame is larger than any screen it runs on, as after a switch to a
# smaller resolution. A second run at 1024x768 (screenmode -q) repeats it
# at that size when the image has screenmode. Pictures: 4012-1-panel and
# 4012-2-panel-1024. Every result is one line
# "trtest: 4012 PASS|FAIL|INFO <what>" on the serial port and in
# OUT/notes.txt.

# Under the harness PATH is a shell variable but not exported.
PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; sync; }
shot() { sleep 3; say "shot $1"; sleep 4; }
result() { say "$*"; note "$*"; }
pass() { result "$1 PASS $2"; }
fail() { result "$1 FAIL $2"; }
info() { result "$1 INFO $2"; }
hh() { timeout 5 /bin/hey "$@"; }
T=/boot/home/users/user/file_panel_frame_test
chmod +x $T 2> /dev/null

# check NAME PICTURE: one run of the test program, its picture and result
check() {
	log=$out/4012-$1.txt
	$T 15 > $log 2>&1 &
	n=0
	while [ $n -lt 30 ] && ! grep -q '^inside \|^error ' $log; do
		sleep 1; n=$((n + 1))
	done
	shot $2
	sed "s/^/4012 $1: /" $log >> "$out/notes.txt"
	screen=$(sed -n 's/^screen //p' $log)
	planted=$(sed -n 's/^planted //p' $log)
	panel=$(sed -n 's/^panel //p' $log)
	if grep -q '^inside yes' $log; then
		pass 4012 "$1: saved frame $planted, screen $screen: the panel opens at $panel, on the screen"
	elif grep -q '^inside no' $log; then
		fail 4012 "$1: saved frame $planted, screen $screen: the panel opens at $panel, off the screen"
	else
		fail 4012 "$1: the test program gave no answer ($(head -3 $log | tr '\n' ' '))"
	fi
	# let the program close its panel and quit before the next step
	sleep 15
}

say start
n=0
while [ $n -lt 40 ] && ! hh application/x-vnd.Be-TSKB get Frame of Window 0 \
		> /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"
shot mk-desktop                      # the host learns the screen size

check boot-mode 4012-1-panel

if command -v screenmode > /dev/null 2>&1; then
	note "4012 screen mode at boot: $(timeout 15 screenmode -s 2>&1)"
	timeout 15 screenmode -l > "$out/4012-modes.txt" 2>&1
	sed 's/^/4012 mode: /' "$out/4012-modes.txt" >> "$out/notes.txt"
	sync
	# -q: no "keep this mode?" question. Each try has a timeout and its
	# outcome goes to the serial port at once. Round 15: the signed-in
	# account gets "Permission denied" (a mode change needs an
	# administrator, like the Display page), so the tries stop there.
	ok=""
	for mode in "1024 768 32" "1024 768" "1024x768"; do
		timeout 15 screenmode -q $mode > "$out/4012-screenmode.txt" 2>&1
		status=$?
		error=$(tr '\n' ' ' < "$out/4012-screenmode.txt")
		info 4012 "screenmode -q $mode: exit $status $error"
		if [ $status = 0 ]; then
			ok=$mode
			break
		fi
		if [ $status = 124 ]; then
			info 4012 "screenmode -q $mode did not return within 15 s"
		fi
		case "$error" in
			*"Permission denied"*) break ;;
		esac
	done
	if [ -n "$ok" ]; then
		sleep 5
		note "4012 screen mode now: $(timeout 15 screenmode -s 2>&1)"
		shot mk-1024                 # the host learns the new size
		check 1024x768 4012-2-panel-1024
	else
		info 4012 "1024x768 not checked: the screen mode did not change ($error); only the boot mode was checked"
	fi
else
	info 4012 "no screenmode in the image; only the boot mode was checked"
fi
# the host copies notes.txt after QEMU quits: write it to disk first
sync
sleep 2
say done
