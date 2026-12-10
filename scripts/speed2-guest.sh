#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Runs in the signed-in session. Planted by scripts/speed2-measure.py.
# Lines for the host start with "speed2:" and are written to /dev/dprintf
# by this script and by /boot/home/users/user/speed2/speed2.

say() {
	printf 'speed2: %s\n' "$*" > /dev/dprintf 2>/dev/null
	printf 'speed2: %s\n' "$*"
}

BIN=/boot/home/users/user/speed2/speed2
HOME_TEST=/boot/home/users/user/speed2
mkdir -p "$HOME_TEST"
printf '<html><body><p>speed2</p></body></html>\n' > "$HOME_TEST/page.html"

# app_server must stay one team for the whole run (GitHub #3933).
as_team() {
	ps 2>/dev/null | grep "servers/app_server" | head -1 | awk '{print $2}'
}
check_as() {
	now=$(as_team)
	if [ -n "$now" ] && [ "$now" = "$AS_FIRST" ]; then
		say "app_server same team $now after $1"
	else
		say "app_server CHANGED team ${now:-none} (was $AS_FIRST) after $1"
	fi
}
# The kernel prints the counters at most every 30 s, on a page fault.
speed_line() {
	sleep 31
	"$BIN" uptime > /dev/null
	say "counters $1: $(grep 'R5 speed: faults' /var/log/syslog 2>/dev/null \
		| tail -1 | sed 's/.*R5 speed: //')"
}

say start
AS_FIRST=$(as_team)
say "app_server team ${AS_FIRST:-none} at start"
"$BIN" uptime
screenmode 1280 800 32 >/dev/null 2>&1
sleep 2
say desktop
"$BIN" uptime
"$BIN" getpid 200000
"$BIN" sysinfo 100000
# Stop the boot prefetch session before the test files are created, so the
# saved cache is the desktop and not the measurement itself.
/bin/boot_process_done > "$HOME_TEST/boot-done.txt" 2>&1
say "boot_process_done $(head -1 "$HOME_TEST/boot-done.txt" 2>/dev/null)"

# A second BFS volume (the host attaches it) holds the 1 GB file. The
# system disk is too small for a file and its copy. Mounting needs the
# root job planted by speed2-measure.py; this account cannot mount.
mkdir -p /speed2
mounted=no
i=0
while [ "$i" -lt 20 ]; do
	if "$BIN" volumes 2>/dev/null | grep -q "name=speed2 "; then
		mounted=yes
		break
	fi
	i=$((i + 1))
	sleep 1
done
"$BIN" volumes
"$BIN" space /boot/home
if [ "$mounted" = yes ]; then
	say "data-volume /speed2"
	"$BIN" space /speed2
else
	say "data-volume missing"
	ls /dev/disk/ata 2>/dev/null | while IFS= read -r line; do
		say "disk $line"
	done
fi

launch_one() {
	name=$1
	sig=$2
	ms=$3
	shift 3
	say "cold-begin $name"
	"$BIN" launch "$name" "$sig" "$ms" "" "$@"
	"$BIN" quit "$name" "$sig"
	say "warm-begin $name"
	"$BIN" launch "$name" "$sig" "$ms" "" "$@"
	"$BIN" quit "$name" "$sig"
}

launch_one StyledEdit application/x-vnd.Haiku-StyledEdit 60000 \
	/boot/system/apps/StyledEdit
launch_one Terminal application/x-vnd.Haiku-Terminal 60000 \
	/boot/system/apps/Terminal
launch_one WebPositive application/x-vnd.Haiku-WebPositive 180000 \
	/boot/system/apps/WebPositive "file://$HOME_TEST/page.html"
check_as launches

say "mkfiles-begin"
"$BIN" mkfiles "$HOME_TEST/many" 1000 64
say "walk-begin"
"$BIN" walk "$HOME_TEST/many"
say "copydir-begin"
"$BIN" copydir "$HOME_TEST/many" "$HOME_TEST/many-copy"
say "tracker-cold-begin"
"$BIN" launch Tracker application/x-vnd.Be-TRAK 60000 many \
	/boot/system/Tracker "$HOME_TEST/many"
say "tracker-warm-begin"
"$BIN" launch TrackerWarm application/x-vnd.Be-TRAK 60000 many-copy \
	/boot/system/Tracker "$HOME_TEST/many-copy"

say "tracker-close-begin"
for w in many many-copy; do
	hey Tracker quit Window "$w" >/dev/null 2>&1
	say "tracker-close $w $?"
done
sleep 2
for round in 1 2 3; do
	"$BIN" launch StyledEdit application/x-vnd.Haiku-StyledEdit 60000 "" \
		/boot/system/apps/StyledEdit
	"$BIN" quit StyledEdit application/x-vnd.Haiku-StyledEdit
done
check_as tracker
if [ "$mounted" = yes ] && [ -f /speed2/big-cold.bin ]; then
	# Written by the host before the boot: this copy reads from the disk.
	speed_line before-copycold
	say "copycold-begin"
	"$BIN" copyfile /speed2/big-cold.bin /speed2/big-cold-copy.bin 65536
	speed_line after-copycold
	rm -f /speed2/big-cold-copy.bin
	check_as copycold
else
	say "copycold skipped"
fi
if [ "$mounted" = yes ]; then
	say "mkbig-begin"
	"$BIN" mkbig /speed2/big.bin 1073741824
	say "copybig-begin"
	"$BIN" copyfile /speed2/big.bin /speed2/big-copy.bin 65536
	speed_line after-copybig
	rm -f /speed2/big-copy.bin /speed2/big.bin
	check_as copybig
else
	say "mkbig skipped"
fi

# The #3933 stress tools, as in scripts/app-quit-stress-guest.sh.
if [ -x "$HOME_TEST/app_quit_stress" ]; then
	say "app-quit-begin"
	APP_QUIT_STRESS_MAX_OPS=256 "$HOME_TEST/app_quit_stress" 150 16 900 2>&1 |
		while IFS= read -r line; do say "aq $line"; done
	"$HOME_TEST/app_quit_stress" 200 8 400 --no-blocker 2>&1 |
		while IFS= read -r line; do say "aq-fast $line"; done
	say "slow windows waited for: $(grep -c "doesn't respond after 3 s" \
		/var/log/syslog 2>/dev/null)"
	check_as app_quit_stress
else
	say "app_quit_stress not planted"
fi
if [ -x "$HOME_TEST/window_stress" ]; then
	say "window-stress-begin"
	"$HOME_TEST/window_stress" 120 4 2>&1 |
		while IFS= read -r line; do say "ws $line"; done
	check_as window_stress
else
	say "window_stress not planted"
fi

if [ -x /bin/jam ] || [ -x /boot/system/bin/jam ]; then
	say "jam present"
else
	say "jam not in this image"
fi
if [ -x /bin/gcc ] || [ -x /boot/system/develop/tools/gcc ]; then
	say "gcc present"
else
	say "gcc not in this image"
fi

grep -E "compose median|opened launch|launch speedup|prefetch|R5 speed|gpu draw warm" \
	/var/log/syslog 2>/dev/null | tail -20 | while IFS= read -r line; do
	say "syslog $line"
done

grep -iE "app_server|debug_server|segment violation|crash" /var/log/syslog \
	2>/dev/null | tail -30 | while IFS= read -r line; do
	say "crashcheck $line"
done
ps 2>/dev/null | grep -q "servers/app_server" && say "app_server alive" || say "app_server gone"
check_as end
ls /boot/home/users/user/Desktop 2>/dev/null | grep -i report | while IFS= read -r line; do
	say "report $line"
done
sync
say done
