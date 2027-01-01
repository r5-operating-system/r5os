#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check of #6580: a network connection that is off in the settings stays
# off when net_server starts. And of a fault that was found on the way: the
# fixed address of a card that is gone went to every card with another driver,
# not to one. In WSL, after the image build:
#
#   TRTEST_ROOT=scripts/net-disabled-root.sh TRTEST_NIC2=e1000 \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# It runs as root before Sign in, takes about three minutes, and starts
# net_server again instead of the computer. Every result is one line
# "trtest: 6580 PASS|FAIL|INFO <what>" on the serial port; the last line is
# "trtest: done". It puts the settings back at the end.
#
# net_server from before the fix should give FAIL for "off in the settings:
# down after a start" and for "one card has the address of the lost card".

PATH=/boot/system/bin:/bin:$PATH
export PATH
settings=/boot/system/settings/network/interfaces
service=x-vnd.Haiku-net_server
address=10.0.2.77
say() { echo "trtest: 6580 $*" > /dev/dprintf 2> /dev/null; }
finish() {
	say "done"
	echo "trtest: done" > /dev/dprintf 2> /dev/null
}
check() {
	# condition as exit code, text
	if [ "$1" -eq 0 ]; then say "PASS $2"; else say "FAIL $2"; fi
}
is_up() { ifconfig "$1" 2> /dev/null | grep 'MTU:' -A 1 | grep -qw up; }
has_address() { ifconfig "$1" 2> /dev/null | grep -q 'inet addr: [1-9]'; }
is_listed() { ifconfig "$1" 2> /dev/null | grep -q 'Hardware type'; }
info() {
	while read -r line; do
		[ -n "$line" ] && say "INFO $line"
	done
}
# [/]: grep must not find itself in the list
running() { ps | grep -q '[/]net_server'; }
# File with the new settings, or none. The settings change while net_server is
# not running: an old one would act on them too.
again() {
	launch_roster stop $service > /dev/null 2>&1
	waited=0
	while running && [ $waited -lt 20 ]; do
		sleep 1
		waited=$((waited + 1))
	done
	if running; then
		say "FAIL net_server still runs $waited s after the stop"
		ps net_server 2>&1 | info
	else
		say "INFO net_server stopped within $waited s"
	fi
	rm -f $settings
	[ -n "$1" ] && cp "$1" $settings
	for each in $cards; do
		ifconfig --delete "$each" 2>&1 | info
	done
	launch_roster start $service 2>&1 | info
	sleep 20
	if ! running; then
		say "FAIL net_server does not run 20 s after the start"
		launch_roster info $service 2>&1 | info
	fi
}
show() {
	for each in $cards; do
		ifconfig "$each" 2>&1 | info
	done
	# "Interface not found!" is also what ifconfig says of a card that the
	# kernel has marked busy. This list has the busy ones, not the lost ones.
	say "INFO all interfaces:"
	ifconfig 2>&1 | info
	ps net_server 2>&1 | info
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
card=$1
say "INFO cards: $1 $2"
mkdir -p "$(dirname $settings)"
[ -f $settings ] && cp $settings /tmp/6580.saved

# 1. as it always was: a card without settings comes up by itself
again
is_up "$card" && has_address "$card"
check $? "without settings: up, with an address"
show

# 2. off in the settings
printf 'interface %s {\n\tdisabled\ttrue\n}\n' "$card" > /tmp/6580.new
again /tmp/6580.new
is_listed "$card"
check $? "off in the settings: still listed"
is_listed "$card" && ! is_up "$card"
check $? "off in the settings: down after a start"
is_up "$2"
check $? "off in the settings: the other card is up"
show

# 3. on again: net_server hears that the file changed
printf 'interface %s {\n\taddress {\n\t\tfamily\tinet\n\t\tauto_config\ttrue\n\t}\n}\n' \
	"$card" > $settings
sleep 20
is_up "$card" && has_address "$card"
check $? "on again: up, with an address"
show

# 4. a card that is gone had a fixed address
printf 'interface /dev/net/gone/0 {\n\taddress {\n\t\tfamily\tinet\n\t\taddress\t%s\n\t\tmask\t255.255.255.0\n\t}\n}\n' \
	$address > /tmp/6580.new
again /tmp/6580.new
count=0
for each in $cards; do
	ifconfig "$each" 2> /dev/null | grep -q "$address" && count=$((count + 1))
done
[ $count -eq 1 ]
check $? "one card has the address of the lost card ($count)"
show

if [ -f /tmp/6580.saved ]; then again /tmp/6580.saved; else again; fi
finish
