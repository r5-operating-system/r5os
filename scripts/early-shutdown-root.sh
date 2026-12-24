#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #5887 and #5895: a restart early in the start does not
# hang or wait for a click, and the first boot processing of the packages is
# done again when it was cut off. Run as root by a launch job at
# initial_volumes_mounted, with scripts/qemu-stability-tests.py (STAB_ROOT),
# on a fresh image. Seven starts:
#
#   1, 2  restart at once, before app_server is up (#5887)
#   3     wait for the image's own first work, put the installer's file there
#         and restart
#   4     wait until package_daemon counted the first attempt, then restart
#         without asking any program: the work is cut off
#   5     the second attempt does the work. Set the count to 3. Restart once
#         the welcome screen has been there for a while.
#   6     package_daemon gives up. Restart as soon as the welcome screen's bar
#         starts (#5895).
#   7     all restarts worked
#
# Every line for the host starts with "stab:"; the last one is "stab: done".
# When a restart does not come in 20 seconds there is a picture of the screen
# (stuck-<start>) and a list of the programs; after two minutes a FAIL. When
# the script hangs too, the run ends at STAB_DEADLINE without a line of the
# next start.
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
count=/boot/system/var/r5-early-shutdown
folder=/boot/system/packages/administrative
file=$folder/FirstBootProcessingNeeded

# the arguments go to shutdown
restart() {
	sync
	say "start $start: restarting $*"
	# asks for the restart and returns at once
	/bin/shutdown -r "$@"
	result=$?
	sleep 20
	say "INFO no restart in 20 seconds (shutdown returned $result)"
	say "shot stuck-$start"
	/bin/ps | while read -r line; do
		say "ps $line"
	done
	sleep 100
	say "FAIL start $start: no restart in two minutes"
	say done
	exit 1
}

logged() { grep -qs "$1" /var/log/syslog*; }
state() { cat "$file" 2> /dev/null || echo "no first boot file"; }
bar_runs() { /bin/ps | grep -v grep | grep -q "Deskbar --installer"; }
counted() { [ "$(state)" = "attempt $1" ]; }
gone() { [ ! -e "$file" ]; }

# wait_for <seconds> <command...>: until the command succeeds
wait_for() {
	left=$1
	shift
	while ! "$@"; do
		[ "$left" -gt 0 ] || return 1
		sleep 1
		left=$((left - 1))
	done
}

# check <text> <command...>
check() {
	text=$1
	shift
	if "$@"; then
		say "PASS $text"
	else
		say "FAIL $text (the file: $(state))"
	fi
}

start=$(($(cat "$count" 2> /dev/null || echo 0) + 1))
mkdir -p /boot/system/var
echo $start > "$count"
# also tells the host to press no keys
say start
say "start $start: $(state)"

case $start in
	1|2)
		restart
		;;
	3)
		check "the log says the first work is done" \
			wait_for 300 logged 'first boot processing of "/boot/system" done'
		mkdir -p "$folder"
		echo "First Boot written by Installer." > "$file"
		restart -q
		;;
	4)
		check "the first attempt is counted before the work" \
			wait_for 120 counted 1
		restart -q
		;;
	5)
		check "work that was cut off is done again" \
			wait_for 120 logged "attempt 2 of 3"
		check "the file is removed after the work" wait_for 300 gone
		echo "attempt 3" > "$file"
		check "the welcome screen started its bar" wait_for 120 bar_runs
		sleep 20
		restart
		;;
	6)
		check "the welcome screen starts its bar" wait_for 120 bar_runs
		restart
		;;
esac

say "PASS six restarts"
check "the log says it gave up after three attempts" \
	wait_for 120 logged "starts, giving up"
check "no fourth attempt" gone
say "INFO shut downs without a window in the log:" \
	"$(cat /var/log/syslog* | grep -c "shutting down without a window")"
sync
say done
