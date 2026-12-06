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

DIR=/boot/home/oom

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

"$DIR/oom_hog" > "$DIR/hog.txt" 2>&1 &
HOG=$!
say "hog started, pid $HOG"

i=0
while kill -0 "$HOG" 2>/dev/null && [ "$i" -lt 240 ]; do
	sleep 1
	i=$((i + 1))
	if [ $((i % 30)) -eq 0 ]; then
		say "hog still there after $i s"
	fi
done
if kill -0 "$HOG" 2>/dev/null; then
	say "hog STILL RUNNING after $i s"
	kill -9 "$HOG"
	wait "$HOG"
else
	wait "$HOG"
	say "hog ended after $i s, exit status $?"
fi
tail -2 "$DIR/hog.txt" | while IFS= read -r line; do say "hog: $line"; done

# The host takes a screenshot now: the notification should be on screen.
sleep 2
say screenshot-now
sleep 6

grep 'R5 out of memory' /var/log/syslog 2>/dev/null \
	| while IFS= read -r line; do say "syslog: $line"; done
closed=$(grep -c 'R5 out of memory: .*closed team' /var/log/syslog 2>/dev/null)
say "closed teams: $closed"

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
