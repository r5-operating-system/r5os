#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Runs in the signed-in session. Planted by scripts/speed2-measure.py.
# Lines for the host start with "speed2:" and are written to /dev/dprintf
# by this script and by /boot/home/speed2/speed2.

say() {
	printf 'speed2: %s\n' "$*" > /dev/dprintf 2>/dev/null
	printf 'speed2: %s\n' "$*"
}

BIN=/boot/home/speed2/speed2
HOME_TEST=/boot/home/speed2
mkdir -p "$HOME_TEST"
printf '<html><body><p>speed2</p></body></html>\n' > "$HOME_TEST/page.html"

say start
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
if [ "$mounted" = yes ]; then
	say "mkbig-begin"
	"$BIN" mkbig /speed2/big.bin 1073741824
	say "copybig-begin"
	"$BIN" copyfile /speed2/big.bin /speed2/big-copy.bin 65536
else
	say "mkbig skipped"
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
ls /boot/home/Desktop 2>/dev/null | grep -i report | while IFS= read -r line; do
	say "report $line"
done
sync
say done
