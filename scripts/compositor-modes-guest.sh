#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for #5633: the compositor goes on while the screen's mode
# changes and programs read the screen. The guest side, run as the signed-in
# person from the UserBootscript:
#
#   TRTEST_GUEST=scripts/compositor-modes-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# 20 mode changes with a screenshot running beside each one. It passes when
# app_server is still the same team, every screenshot ended within 30 s, and
# app_server wrote none of the lines below to the syslog. Picture:
# 5633-end, a whole desktop with two windows.
# The software renderer has no scanout, so the waits for a frame in flight
# (#5633, 17, 18 and 29) do not happen here; they need a GPU.

PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
shot() { sleep 3; say "shot $1"; sleep 4; }
result() { say "$*"; note "$*"; }
SYSLOG=/var/log/syslog

server() { ps | awk '/servers\/app_server/ { for (i = 1; i <= NF; i++)
	if ($i ~ /^[0-9]+$/) { print $i; exit } }'; }

before=$(server)
start=$(wc -l < "$SYSLOG")
StyledEdit &
sleep 3
Terminal &
sleep 3

late=0
i=0
while [ $i -lt 20 ]; do
	timeout 30 screenshot -s "/tmp/modes-$i.png" > /dev/null 2>&1 &
	reader=$!
	if [ $((i % 2)) -eq 0 ]; then
		screenmode -q 1024 768 32 > /dev/null 2>&1
	else
		screenmode -q 1280 800 32 > /dev/null 2>&1
	fi
	wait $reader
	[ $? -eq 124 ] && late=$((late + 1))
	rm -f "/tmp/modes-$i.png"
	i=$((i + 1))
	sleep 1
done
shot 5633-end

if [ -n "$before" ] && [ "$(server)" = "$before" ]; then
	result "5633 PASS app_server is still team $before"
else
	result "5633 FAIL app_server was team '$before', is '$(server)'"
fi
if [ $late -eq 0 ]; then
	result "5633 PASS 20 screenshots during 20 mode changes"
else
	result "5633 FAIL $late screenshots took more than 30 s"
fi
bad=$(tail -n +"$((start + 1))" "$SYSLOG" | grep "app_server" | grep -E \
	"gpu compositor off|gpu draw failed|fence timeout|device lost|still busy|outside the compose slot")
if [ -z "$bad" ]; then
	result "5633 PASS no compositor failure in the syslog"
else
	echo "$bad" >> "$out/notes.txt"
	result "5633 FAIL $(echo "$bad" | wc -l) compositor lines, see notes.txt"
fi
say done
