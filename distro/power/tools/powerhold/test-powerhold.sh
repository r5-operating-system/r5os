#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU test of the screen holds (docs/design/KEEP-SCREEN-ON.md, "Test").
# Run in a Terminal on the desktop of a signed-in person whose screen saver
# is on with "Start screen saver after" at 1 minute. Do not touch the mouse
# or the keyboard while it runs (about 5 minutes): input resets the timers.
# Every result line starts with "powerhold-test:" and also goes to
# /dev/dprintf, so the host sees it in the serial log.

say()
{
	echo "powerhold-test: $*"
	echo "powerhold-test: $*" > /dev/dprintf 2>/dev/null
}

blankers()
{
	ps | grep -c "[s]creen_blanker"
}

stop_blanker()
{
	hey application/x-vnd.Haiku.screenBlanker quit > /dev/null 2>&1
	sleep 2
}

failed=0
check()
{
	if [ "$1" = "$2" ]; then
		say "$3 ok"
	else
		say "$3 FAIL (got $1, want $2)"
		failed=1
	fi
}

stop_blanker

# 1. A hold keeps the screen saver off for longer than its blank time.
powerhold display 0 "QEMU test" > /dev/null &
holder=$!
sleep 2
powerhold --list | while read -r line; do say "list $line"; done
check "$(powerhold --list | grep -c '^powerhold')" 1 "listed"
sleep 100
check "$(blankers)" 0 "held"

# 2. The holder dies without releasing (no destructor): the power service
# drops the hold within 5 s, and the screen saver starts within its blank
# time after that.
kill -9 "$holder"
sleep 90
check "$(blankers)" 1 "dropped after kill"
check "$(powerhold --list | grep -c '^powerhold')" 0 "list empty after kill"
stop_blanker

# 3. A hold that ends normally (the destructor releases it).
powerhold display 5 "short" > /dev/null
check "$(powerhold --list | grep -c '^powerhold')" 0 "released"

# 4. Only display holds keep the screen saver off: with an awake hold the
# screen saver still comes, one blank time after the short display hold of
# step 3 ended.
powerhold awake 0 "awake only" > /dev/null &
awake=$!
sleep 2
check "$(powerhold --list | grep -c 'awake only')" 1 "awake hold listed"
sleep 75
check "$(blankers)" 1 "awake hold does not hold the screen saver"
kill "$awake" 2> /dev/null
stop_blanker

syslog | grep "power_daemon: hold" | tail -n 8 \
	| while read -r line; do say "syslog $line"; done

if [ $failed = 0 ]; then
	say "done ok"
else
	say "done FAIL"
fi
exit $failed
