#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Root launch job for scripts/skia-direct-guest.sh: app_server's RAM
# (listarea needs root for another user's team) every 10 s for 60
# minutes, as "stab: rootmem" lines.
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
i=0
while [ $i -lt 360 ]; do
	sleep 10
	i=$((i + 1))
	id=$(ps | awk '/servers\/app_server/ {print $2; exit}')
	[ -z "$id" ] && continue
	total=0
	for h in $(listarea "$id" | awk 'NF >= 10 && $1 ~ /^[0-9]+$/ {print $(NF-5)}'); do
		total=$((total + 0x$h))
	done
	say "rootmem app_server team $id ram $((total / 1048576)) MB"
done
