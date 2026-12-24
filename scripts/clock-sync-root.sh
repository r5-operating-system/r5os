#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The root half of scripts/clock-sync-guest.sh (issue #5668).
#
# First start: puts the clock two hours back while the network is down, and
# sees that the sync sets it right when the network is up again; does the
# same with automatic time off, when the clock must stay wrong; and plants a
# job with "interval 60". Second start: counts how often that job ran.
#
# Not here: the four hours themselves, and Wi-Fi.

PATH=/boot/system/bin:/bin:$PATH
export PATH
settings="/boot/system/settings/networktime settings"
job=/boot/system/settings/launch/r5-interval-test
ticks=/boot/system/settings/r5-interval-ticks
notes=/tmp/r5-clock-notes
rm -f "$notes" /tmp/r5-clock-done
result() {
	echo "trtest: clock $*" > /dev/dprintf 2> /dev/null
	echo "$*" >> "$notes"
}
# What launch_daemon thinks of the job, after a step that failed.
job_log() {
	launch_roster info update-time 2>&1 | grep -i 'condition\|event\|\[' \
		| while read -r line; do result "INFO info: $line"; done
	launch_roster log --limit 12 update-time 2>&1 \
		| while read -r line; do result "INFO log: $line"; done
}
finish() { sync; touch /tmp/r5-clock-done; exit 0; }
# Seconds since the start: not the clock, which this script changes.
wait_for_sync() {
	# wait_for_sync SECONDS WRONG_TIME: until the clock left WRONG_TIME
	n=0
	while [ $n -lt "$1" ]; do
		now=$(date +%s)
		[ $((now - $2)) -gt 3600 ] && return 0
		sleep 1
		n=$((n + 1))
	done
	return 1
}
set_back() {
	# two hours back; prints the time that was set
	wrong=$(($(date +%s) - 7200))
	date -s "@$wrong" > /dev/null 2>&1
	echo $wrong
}

if [ -e "$job" ]; then
	# Second start. The first line comes one interval after the start.
	sleep 200
	count=$(wc -l < "$ticks" 2> /dev/null || echo 0)
	count=$((count))
	if [ $count -ge 2 ] && [ $count -le 4 ]; then
		result "PASS interval 60 ran $count times in about 200 seconds"
	else
		result "FAIL interval 60 ran $count times in about 200 seconds"
	fi
	rm -f "$job" "$ticks"
	finish
fi

# First start. Wait for the sync at the start.
sleep 75
if [ -e "$settings" ]; then
	result "PASS the sync at the start wrote its time"
else
	result "FAIL no sync at the start (does QEMU reach a time server?)"
	job_log
fi
device=$(ifconfig | grep -o '^/dev/net/[^ ]*' | head -1)
result "INFO device $device"

ifconfig "$device" down
sleep 5
wrong=$(set_back)
if [ $(($(date +%s) - wrong)) -lt 60 ]; then
	result "PASS the clock is two hours back"
else
	result "FAIL the clock was not set back"
fi
ifconfig "$device" up
if wait_for_sync 90 "$wrong"; then
	result "PASS the clock is right again after the network came back"
else
	result "FAIL the clock is still wrong 90 seconds after the network came back"
	job_log
fi
sleep 5

# Automatic time off: an empty file has no "synchronize at boot".
cp "$settings" /tmp/r5-clock-settings
: > "$settings"
ifconfig "$device" down
sleep 5
wrong=$(set_back)
ifconfig "$device" up
if wait_for_sync 75 "$wrong"; then
	result "FAIL the clock was set although automatic time is off"
	job_log
else
	result "PASS the clock is left alone while automatic time is off"
fi
cp /tmp/r5-clock-settings "$settings"

# On again, with the file as Time wrote it.
ifconfig "$device" down
sleep 5
wrong=$(set_back)
ifconfig "$device" up
if wait_for_sync 90 "$wrong"; then
	result "PASS the clock is right again with automatic time on again"
else
	result "FAIL the clock is still wrong with automatic time on again"
	job_log
fi
/boot/system/preferences/Time --update > /tmp/r5-clock-update 2>&1
result "INFO Time --update: $(cat /tmp/r5-clock-update)"

mkdir -p "$(dirname "$job")"
rm -f "$ticks"
cat > "$job" <<END
job r5-interval-test {
	launch /bin/sh -c "date >> $ticks"
	on {
		interval 60
	}
}
END
result "INFO start this disk once more for the interval"
finish
