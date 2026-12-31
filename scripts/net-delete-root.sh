#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check of #6621: net_server stops, both network cards are removed, and
# net_server starts again. Before the repair the kernel stopped with a page
# fault in the ipv6 add-on, in one of the first rounds. In WSL, after the
# image build:
#
#   TRTEST_ROOT=scripts/net-delete-root.sh TRTEST_NIC2=e1000 \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# It runs as root before Sign in and takes about four minutes. Every result is
# one line "trtest: 6621 PASS|FAIL|INFO <what>" on the serial port; the last
# line is "trtest: done". If that line is missing, look for "PAGE FAULT" or
# "PANIC" on the serial port: the kernel stopped.
#
# Six rounds wait 3 s between the stop and the removal. Two more wait 1 s, so
# that net_server may still be closing its sockets.

PATH=/boot/system/bin:/bin:$PATH
export PATH
service=x-vnd.Haiku-net_server
say() { echo "trtest: 6621 $*" > /dev/dprintf 2> /dev/null; }
finish() {
	say "done"
	echo "trtest: done" > /dev/dprintf 2> /dev/null
}
check() {
	# condition as exit code, text
	if [ "$1" -eq 0 ]; then say "PASS $2"; else say "FAIL $2"; fi
}
is_listed() { ifconfig "$1" 2> /dev/null | grep -q 'Hardware type'; }
has_address() { ifconfig "$1" 2> /dev/null | grep -q 'inet addr: [1-9]'; }
info() {
	while read -r line; do
		[ -n "$line" ] && say "INFO $line"
	done
}
both_have_an_address() {
	# seconds to wait at most
	waited=0
	while [ $waited -lt "$1" ]; do
		has_address "$first" && has_address "$second" && return 0
		sleep 1
		waited=$((waited + 1))
	done
	return 1
}

cards=
for i in 1 2 3 4 5 6 7 8 9 10; do
	cards=$(find /dev/net -type c 2> /dev/null | grep -v '/tun\|/tap\|loop')
	[ "$(echo $cards | wc -w)" -ge 2 ] && break
	sleep 2
done
set -- $cards
if [ $# -lt 2 ]; then
	say "FAIL two network cards are needed, there is: $cards"
	finish
	exit 1
fi
first=$1
second=$2
say "INFO cards: $first $second"
both_have_an_address 60
check $? "at the start: both cards have an address"

round=0
for pause in 3 3 3 3 3 3 1 1; do
	round=$((round + 1))
	say "INFO round $round, $pause s"
	launch_roster stop $service 2>&1 | info
	sleep $pause
	ifconfig --delete "$first" 2>&1 | info
	ifconfig --delete "$second" 2>&1 | info
	if [ $pause -eq 3 ]; then
		! is_listed "$first" && ! is_listed "$second"
		check $? "round $round: both cards are gone"
	fi
	launch_roster start $service 2>&1 | info
	both_have_an_address 40
	result=$?
	check $result "round $round: both cards are back with an address"
	if [ $result -ne 0 ]; then
		ifconfig 2>&1 | info
		ps net_server 2>&1 | info
		# why the kernel refused a card, and when mDNS joined its groups
		grep "could not add\|mdns: joined" /boot/system/var/log/syslog \
			2> /dev/null | tail -n 12 | info
	fi
done
finish
