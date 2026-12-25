#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The root half of the sleep test that a person does with the mouse
# (docs/POWER.md, section 6, "What to click in QEMU"), for
# scripts/qemu-stability-tests.py as STAB_ROOT with STAB_SLEEP=1 and
# STAB_SLEEP_SETTINGS="automatic true". The person asks for a state from a
# Terminal by making a file; this does what only root can:
#
#	touch /tmp/refuse	the driver r5_sleep_test refuses every sleep
#	touch /tmp/allow	it no longer does
#	touch /tmp/failed	as after a wake that failed, from the next start
#
# It removes the file when it is done. It never ends, and it reports nothing: the
# person looks at the screen.
TEST=/dev/misc/r5_sleep_test
MARK=/boot/system/var/log/r5-sleep-mark
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }

say "click test: ready"
while :; do
	for state in refuse allow failed; do
		[ -e /tmp/$state ] || continue
		case $state in
			refuse) echo refuse > $TEST ;;
			allow) echo off > $TEST ;;
			failed) : > $MARK && sync ;;
		esac
		say "click test: $state exit=$?"
		rm -f /tmp/$state
	done
	sleep 1
done
