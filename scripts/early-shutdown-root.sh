#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #5887: restarting very early in the start does not hang,
# and the first boot processing of the packages is done when it was cut off.
# Run as root by a launch job at initial_volumes_mounted, with
# scripts/qemu-stability-tests.py (STAB_ROOT), on a fresh image. Six starts:
#
#   1, 2  restart at once. The installer's file is there from start 1 on.
#   3     wait until the packages are done, then restart. The file now says
#         that the work was tried three times.
#   4, 5  restart at once
#   6     the file is gone, and the log says why.
#
# Every line for the host starts with "stab:"; the last one is "stab: done".
# When a restart hangs, the script says so after two minutes; when the script
# hangs too, the run ends at STAB_DEADLINE without a line of the next start.
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
count=/boot/system/var/r5-early-shutdown
folder=/boot/system/packages/administrative
file=$folder/FirstBootProcessingNeeded

restart() {
	sync
	say "5887 start $start: restarting"
	# asks for the restart and returns at once
	/bin/shutdown -r
	result=$?
	sleep 120
	say "5887 FAIL no restart in two minutes (shutdown returned $result)"
	say done
	exit 1
}

logged() { grep -qs "$1" /var/log/syslog*; }

wait_gone() {
	n=0
	while [ -e "$file" ] && [ $n -lt "$1" ]; do
		sleep 1
		n=$((n + 1))
	done
	[ ! -e "$file" ]
}

start=$(($(cat "$count" 2> /dev/null || echo 0) + 1))
mkdir -p /boot/system/var
echo $start > "$count"
# also tells the host to press no keys
say start
say "5887 start $start: $(cat "$file" 2> /dev/null || echo "no first boot file")"

case $start in
	1)
		mkdir -p "$folder"
		echo "First Boot written by Installer." > "$file"
		restart
		;;
	3)
		if wait_gone 300; then
			say "5887 PASS the first boot file is gone"
		else
			say "5887 FAIL the first boot file is still there: $(cat "$file")"
		fi
		sleep 5
		if logged 'first boot processing of "/boot/system" done'; then
			say "5887 PASS the log says it is done"
		else
			say "5887 FAIL the log does not say it is done"
		fi
		if logged 'attempt 2 of 3'; then
			say "5887 PASS work that was cut off was done again"
		else
			say "5887 INFO the work was done before a restart could cut it off"
		fi
		echo "attempt 3" > "$file"
		restart
		;;
	2|4|5)
		restart
		;;
esac

say "5887 PASS five restarts"
if wait_gone 120; then
	say "5887 PASS no fourth attempt"
else
	say "5887 FAIL the first boot file is still there: $(cat "$file")"
fi
sleep 5
if logged "starts, giving up"; then
	say "5887 PASS the log says it gave up"
else
	say "5887 FAIL the log does not say it gave up"
fi
say "5887 INFO shut downs without a window in the log:" \
	"$(cat /var/log/syslog* | grep -c "without a window")"
rm -f "$count"
sync
say done
