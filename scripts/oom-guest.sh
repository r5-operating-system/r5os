#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Runs in the signed-in session. Planted by scripts/oom-measure.py.
# Fills memory with oom_hog (distro/tests/kernel/oom_hog.cpp) and reports
# what the out-of-memory handling did (docs/KERNEL.md, "Out of memory").
# Lines for the host start with "oom:" and go to /dev/dprintf.

say() {
	printf 'oom: %s\n' "$*" > /dev/dprintf 2>/dev/null
	printf 'oom: %s\n' "$*"
}

DIR=/boot/home/users/user/oom

team_of() {
	ps 2>/dev/null | grep "$1" | grep -v grep | head -1 | awk '{print $2}'
}

say start
sleep 20
AS_FIRST=$(team_of servers/app_server)
REG_FIRST=$(team_of servers/registrar)
say "app_server team ${AS_FIRST:-none}, registrar team ${REG_FIRST:-none}"
say "before: $(grep -c 'R5 out of memory' /var/log/syslog 2>/dev/null) syslog lines"
grep 'kept from user memory' /var/log/syslog 2>/dev/null | tail -1 \
	| while IFS= read -r line; do say "syslog: $line"; done

LANGUAGE=$(cat "$DIR/language" 2>/dev/null)
if [ -n "$LANGUAGE" ]; then
	"$DIR/oom_locale" "$LANGUAGE" 2>&1 | while IFS= read -r line; do say "locale: $line"; done
	/system/servers/notification_server > /dev/null 2>&1 &
	sleep 5
	say "notification servers: $(ps | grep -c '[n]otification_server')"
fi

# swap is on when the kernel made the swap file (automatic: as large as RAM)
say "swap file: $(ls -l /boot/system/var/swap 2>&1)"

HUGE=$(cat "$DIR/huge" 2>/dev/null)
if [ -n "$HUGE" ]; then
	"$DIR/oom_hog" huge "$HUGE" > "$DIR/huge.txt" 2>&1
	say "huge exit status $?"
fi

# Protected-holder test (oom-measure.py --protected-hog): small teams that
# keep their memory, started before the hog. The kernel setting
# r5_oom_test_protect protects the hog (oom_hog) but not these (oom_small).
SMALLS=$(cat "$DIR/smalls" 2>/dev/null)
SMALL_MB=$(cat "$DIR/small_mb" 2>/dev/null)
SMALL_PIDS=""
if [ -n "$SMALLS" ] && [ "$SMALLS" -gt 0 ]; then
	cp "$DIR/oom_hog" "$DIR/oom_small"
	n=1
	while [ "$n" -le "$SMALLS" ]; do
		"$DIR/oom_small" "$SMALL_MB" 0 hold > "$DIR/small$n.txt" 2>&1 &
		SMALL_PIDS="$SMALL_PIDS $!"
		n=$((n + 1))
	done
	tries=0
	while [ "$tries" -lt 120 ]; do
		ready=$(cat "$DIR"/small*.txt 2>/dev/null | grep -c 'limit reached')
		[ "$ready" -ge "$SMALLS" ] && break
		sleep 1
		tries=$((tries + 1))
	done
	say "small teams ready: $ready of $SMALLS, $SMALL_MB MB each"
fi

HOGS=$(cat "$DIR/hogs" 2>/dev/null)
[ -n "$HOGS" ] || HOGS=1
PIDS=""
# All hogs start now, the later ones wait a second each by themselves: no
# fork() while memory is full. bash quits when a fork fails.
SECONDS=0
n=1
while [ "$n" -le "$HOGS" ]; do
	"$DIR/oom_hog" 0 $(( (n - 1) * 1000 )) > "$DIR/hog$n.txt" 2>&1 &
	PIDS="$PIDS $!"
	say "hog $n started, pid $!"
	n=$((n + 1))
done

# the builtin wait needs no fork; the host stops the run if a hog stays
for pid in $PIDS; do
	wait "$pid"
	say "hog $pid ended after $SECONDS s, exit status $?"
done
n=1
while [ "$n" -le "$HOGS" ]; do
	tail -1 "$DIR/hog$n.txt" | while IFS= read -r line; do say "hog $n: $line"; done
	n=$((n + 1))
done

# The host takes a screenshot now: the notification should be on screen.
sleep 2
say screenshot-now
sleep 6

grep 'R5 out of memory' /var/log/syslog 2>/dev/null \
	| while IFS= read -r line; do say "syslog: $line"; done
closed=$(grep -c 'R5 out of memory: .*closed team' /var/log/syslog 2>/dev/null)
say "closed teams: $closed"
if [ -n "$SMALL_PIDS" ]; then
	alive=0
	for pid in $SMALL_PIDS; do
		kill -0 "$pid" 2>/dev/null && alive=$((alive + 1))
	done
	say "small teams alive: $alive of $SMALLS"
	for pid in $SMALL_PIDS; do
		kill "$pid" 2>/dev/null
	done
fi

AS_NOW=$(team_of servers/app_server)
if [ -n "$AS_NOW" ] && [ "$AS_NOW" = "$AS_FIRST" ]; then
	say "app_server same team $AS_NOW"
else
	say "app_server CHANGED team ${AS_NOW:-none} (was ${AS_FIRST:-none})"
fi
REG_NOW=$(team_of servers/registrar)
if [ -n "$REG_NOW" ] && [ "$REG_NOW" = "$REG_FIRST" ]; then
	say "registrar same team $REG_NOW"
else
	say "registrar CHANGED team ${REG_NOW:-none} (was ${REG_FIRST:-none})"
fi
sleep 10
for name in Tracker Deskbar notification_server; do
	team=$(team_of "/$name")
	say "$name team ${team:-none}"
done
say done
