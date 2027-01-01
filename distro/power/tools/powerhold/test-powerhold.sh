#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU test of the screen holds (docs/design/KEEP-SCREEN-ON.md, "Test").
# Run on the desktop of a signed-in person whose screen saver is on with
# "Start screen saver after" at 1 minute and no password. Do not touch the
# mouse or the keyboard while it runs (about 5 minutes): input resets the
# timers. It may start while a screen saver already runs: every step takes
# its hold first and only then quits the screen saver, because quitting it
# is not input and the filter starts it again within 5 s without a hold.
# Every result line starts with "powerhold-test:" and also goes to
# /dev/dprintf, so the host sees it in the serial log. Exit 0: passed,
# 1: a check failed, 2: the test could not run.

say()
{
	echo "powerhold-test: $*"
	echo "powerhold-test: $*" > /dev/dprintf 2>/dev/null
}

# The team ids of the running screen savers, one per line (ps: Team Id ...).
blanker_teams()
{
	ps | awk '$1 ~ /\/screen_blanker$/ { print $2 }'
}

blankers()
{
	blanker_teams | wc -l | tr -d ' '
}

# Asks the screen saver to quit (its signature, ScreenSaverSettings.h). Not
# input: without a display hold the filter starts it again.
stop_blanker()
{
	hey application/x-vnd.Haiku.screenblanker quit > /dev/null 2>&1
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

# With a display hold running: quit a screen saver that runs and make sure
# none is running after two filter checks. A screen saver that is the same
# team as before did not quit (the test cannot run); a new one means the
# hold does not hold.
quit_blanker_under_hold()
{
	before=$(blanker_teams)
	[ -n "$before" ] && stop_blanker
	sleep 10
	after=$(blanker_teams)
	if [ -z "$after" ]; then
		say "$1: no screen saver ok"
		return 0
	fi
	if [ -n "$before" ] && [ "$before" = "$after" ]; then
		say "$1: the screen saver (team $after) did not quit; is a password" \
			"set in the Screen saver preference? CANNOT RUN"
		kill "$holder" 2> /dev/null
		exit 2
	fi
	say "$1: a screen saver started under the hold (team $after) FAIL"
	failed=1
	return 1
}

# 1. A hold keeps the screen saver off for longer than its blank time.
powerhold display 0 "QEMU test" > /dev/null &
holder=$!
sleep 2
powerhold --list | while read -r line; do say "list $line"; done
check "$(powerhold --list | grep -c '^powerhold')" 1 "listed"
quit_blanker_under_hold "held, start"
sleep 90
check "$(blankers)" 0 "held"

# 2. The holder dies without releasing (no destructor): the power service
# drops the hold within 5 s, and the screen saver starts within its blank
# time after that.
kill -9 "$holder"
sleep 8
check "$(powerhold --list | grep -c '^powerhold')" 0 "list empty after kill"
sleep 80
check "$(blankers)" 1 "screen saver after kill"

# 3. A hold that ends normally (the destructor releases it). It is taken
# while the screen saver of step 2 runs, which is then quit.
powerhold display 15 "short" > /dev/null &
holder=$!
sleep 2
quit_blanker_under_hold "short hold"
wait "$holder"
check "$(powerhold --list | grep -c '^powerhold')" 0 "released"

# 4. Only display holds keep the screen saver off: with an awake hold the
# screen saver still comes, one blank time after the short display hold of
# step 3 ended.
powerhold awake 0 "awake only" > /dev/null &
awake=$!
sleep 2
check "$(powerhold --list | grep -c 'awake only')" 1 "awake hold listed"
check "$(blankers)" 0 "no screen saver right after the display hold"
sleep 75
check "$(blankers)" 1 "awake hold does not hold the screen saver"
kill "$awake" 2> /dev/null

grep -E "power_daemon: (hold|input_server)|input_server: screen saver" \
	/boot/system/var/log/syslog | tail -n 12 \
	| while read -r line; do say "syslog $line"; done

if [ $failed = 0 ]; then
	say "done ok"
else
	say "done FAIL"
fi
exit $failed
