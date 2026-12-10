#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# MEASUREMENT ONLY (docs/design/APP-SERVER-LINK.md, point 1). Planted as
# /boot/home/users/user/stabtest by scripts/qemu-app-server-link.py. Runs in the
# signed-in session and drives the scenarios of the app_server link
# measurement. Every line for the host starts with "stab:" and goes to
# /dev/dprintf; the host does the mouse and keyboard work for the lines
# "stab: wheel|click|type|resize ..." and the guest waits that long.
# The counters themselves are the "r5link", "r5reply", "r5srv" and
# "r5code" lines that the measurement build writes to the serial line.
mkdir /tmp/stabtest.lock 2>/dev/null || exit 0
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
T=/boot/home/users/user/stabtests
SYSLOG=/var/log/syslog
say start
sleep 5
screenmode 1280 800 32 >/dev/null 2>&1
sleep 2

lines() { wc -l < "$SYSLOG" 2>/dev/null || echo 0; }

# begin NAME / end NAME: markers on the serial line, and the app_server
# report lines (gpu_debug) of that stretch of the syslog after "end"
begin() {
	say "begin $1"
	SYSLOG_START=$(lines)
}
end() {
	say "end $1"
	tail -n +"$((SYSLOG_START + 1))" "$SYSLOG" 2>/dev/null \
		| grep "app_server: " | while IFS= read -r line; do
			say "syslog $1 $line"
		done
}
frame() {
	# hey: the window frame of the content, left top right bottom
	hey "$1" set Frame of Window "$2" to "BRect($3,$4,$5,$6)" >/dev/null 2>&1
}

# test data: a folder with 5000 files, a long text, a long page
mkdir -p /boot/home/users/user/many
cd /boot/home/users/user/many || exit 1
i=0
while [ "$i" -lt 5000 ]; do
	: > "file-$i.txt"
	i=$((i + 1))
done
cd /boot/home/users/user || exit 1
i=0
while [ "$i" -lt 4000 ]; do
	echo "Line $i: the quick brown fox jumps over the lazy dog, again and again."
	i=$((i + 1))
done > /boot/home/users/user/long.txt
{
	echo "<html><head><title>long page</title></head><body>"
	i=0
	while [ "$i" -lt 600 ]; do
		echo "<h3>Section $i</h3><p>Lorem ipsum dolor sit amet, consectetur"
		echo "adipiscing elit, sed do eiusmod tempor incididunt ut labore et"
		echo "dolore magna aliqua. <b>Bold</b> and <i>italic</i> text,"
		echo "<a href=\"#s$i\">a link</a>, and a list:</p><ul><li>one</li>"
		echo "<li>two</li><li>three</li></ul>"
		i=$((i + 1))
	done
	echo "</body></html>"
} > /boot/home/users/user/long.html
say "data ready $(ls /boot/home/users/user/many | wc -l) files"

# PART=edit (second run): only the StyledEdit scenarios
PART=${1:-all}
if [ "$PART" != edit ]; then
# 0. idle: what the desktop sends with nothing happening
begin idle
sleep 20
end idle

# 1. Tracker, a folder with 5000 files, scrolled with the wheel
open /boot/home/users/user/many
sleep 10
frame Tracker many 100 60 900 700
sleep 3
say shot tracker
begin tracker
say wheel 500 380 30 30
sleep 32
end tracker
# close the folder window only; Tracker and the desktop stay
hey Tracker quit Window many >/dev/null 2>&1
sleep 3

fi
# 2. StyledEdit: typing, then scrolling, then resizing the window
/boot/system/apps/StyledEdit /boot/home/users/user/long.txt >/dev/null 2>&1 &
SE_PID=$!
sleep 8
frame StyledEdit long.txt 100 60 900 700
sleep 3
say click 500 380
sleep 1
say shot stylededit
begin type
say type 30
sleep 32
end type
begin edit-scroll
say wheel 500 380 30 30
sleep 32
end edit-scroll
begin resize
say resize 903 703 30
sleep 33
end resize
say shot after-resize
# the typed text is not saved: the program is ended, not asked to quit
kill -9 "$SE_PID" >/dev/null 2>&1
sleep 3

if [ "$PART" != edit ]; then
# 3. Aomi, a long local page, scrolled with the wheel. Without a title
# after 120 s the scenario still runs and the log says so.
export AOMI_LOG=/boot/home/users/user/aomi-events.log
rm -f "$AOMI_LOG"
/boot/system/apps/Aomi "file:///boot/home/users/user/long.html" >/boot/home/users/user/aomi.txt 2>&1 &
AOMI_PID=$!
i=0
while [ "$i" -lt 120 ]; do
	grep -q "title tab=0" "$AOMI_LOG" 2>/dev/null && break
	sleep 1
	i=$((i + 1))
done
say "aomi title: $(grep 'title tab=0' "$AOMI_LOG" 2>/dev/null | head -1)"
sleep 10
say shot aomi
begin aomi
say wheel 640 450 30 30
sleep 32
end aomi
say shot aomi-after
kill "$AOMI_PID" >/dev/null 2>&1
sleep 5

# 4. window_stress: open and close windows for 60 s, 4 threads
begin windows
"$T/window_stress" 60 4 2>&1 | while IFS= read -r line; do say "$line"; done
end windows

fi
say done
sync
