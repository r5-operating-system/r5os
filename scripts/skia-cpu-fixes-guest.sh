#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Skia CPU fixes (7 Dec 2026): the About R5 page, a Writan menu opened and
# hovered, and Writan scrolled over a picture and back. The host
# (scripts/qemu-skia-cpu-fixes.py) moves the mouse and takes the
# screendumps; this script places the windows and says when. The host acts
# on the lines in order, so nothing here changes the screen after "menu".
mkdir /tmp/stabtest.lock 2>/dev/null || exit 0
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
WRITAN=application/x-vnd.R5-Writan
SETTINGS=application/x-vnd.R5OS-Settings
say start
sleep 20
say "draw: $(grep -o 'gpu draw[^,]*' /var/log/syslog | sort | uniq -c \
	| head -5 | tr '\n' ' ')"

memory() {
	grep -o 'window memory [0-9]* MB, of which back buffers [0-9]* MB' \
		/var/log/syslog | tail -1
}

# Many windows opened, resized and closed: the back buffers are made and
# freed with them (the destructor path of QEMU run 1, the window memory
# budget). app_server must still run, and the memory must come back.
say "memory before: $(memory)"
STYLED=application/x-vnd.Haiku-StyledEdit
n=0
while [ $n -lt 12 ]; do
	/boot/system/apps/StyledEdit > /dev/null 2>&1 &
	i=0
	while [ $i -lt 20 ]; do
		hey $STYLED get Frame of Window 0 > /dev/null 2>&1 && break
		sleep 1
		i=$((i + 1))
	done
	hey $STYLED set Frame of Window 0 to "BRect(60,60,700,500)" \
		> /dev/null 2>&1
	sleep 1
	hey $STYLED set Frame of Window 0 to "BRect(80,80,1100,740)" \
		> /dev/null 2>&1
	sleep 1
	hey $STYLED set Frame of Window 0 to "BRect(120,120,400,300)" \
		> /dev/null 2>&1
	sleep 1
	hey $STYLED quit > /dev/null 2>&1
	sleep 2
	n=$((n + 1))
done
sleep 12
say "churn: $n windows, app_server $(ps | grep -c '/app_server'), crashes $(grep -c 'entered the debugger' /var/log/syslog)"
say "memory after: $(memory)"

# About R5: its header animates for about 7 s
open_about() {
	for app in /boot/system/apps/Settings /boot/system/preferences/Settings; do
		if [ -x $app ]; then
			$app --page about > /dev/null 2>&1 &
			return
		fi
	done
	/boot/system/apps/AboutSystem > /dev/null 2>&1 &
}
open_about
sleep 6
hey $SETTINGS set Frame of Window 0 to "BRect(100,80,1130,690)" \
	> /dev/null 2>&1
sleep 14
say "shot about"
sleep 3
hey $SETTINGS quit > /dev/null 2>&1
sleep 3

# Writan with the test document
/boot/system/apps/Writan /boot/home/users/user/scroll-test.docx > /dev/null 2>&1 &
i=0
while [ $i -lt 60 ]; do
	hey $WRITAN get Title of Window 0 2>/dev/null | grep -q "scroll-test" \
		&& break
	sleep 2
	i=$((i + 1))
done
say "writan: $(hey $WRITAN get Title of Window 0 2>&1 | head -c 80)"
hey $WRITAN set Frame of Window 0 to "BRect(40,40,1000,760)" > /dev/null 2>&1
sleep 15
say "menu"
say "scroll"
say "syslog: $(grep -c -i 'debug_server\|crash' /var/log/syslog)"
say "memory end: $(memory)"
say done
