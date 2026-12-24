#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# STAB_ROOT of the sleep test (docs/POWER.md, section 6), for
# scripts/qemu-stability-tests.py with STAB_SLEEP. Runs as root.
#
#  1. ten times: sleep, and wake by the clock after 5 s, with every disk busy
#  2. a program that does not get ready: the sleep goes on after 5 s
#  3. a sleep the computer does not wake from (the host resets it): after the
#     next start sleep is off, until r5sleep --allow
#
# Every line for the host starts with "stab:". A line with FAIL is a failure.
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
STAGE=/boot/system/var/log/sleep-test-stage
ROUNDS=10

fail=0
bad() { say "sleep FAIL $*"; fail=1; }

# The desktop first: the sleep has to stop a working session.
tries=0
while ! ps | grep -q '/Deskbar$\|/Deskbar ' && [ $tries -lt 300 ]; do
	sleep 1
	tries=$((tries + 1))
done
sleep 15

# --- after the reset of part 3
if [ -e "$STAGE" ]; then
	rm -f "$STAGE"
	out=$(r5sleep --wake 5 2>&1) && bad "slept after a wake that failed"
	case "$out" in
		*"did not wake up"*) say "sleep off after a failed wake ok" ;;
		*) bad "wrong reason after a failed wake: $out" ;;
	esac
	r5sleep --allow || bad "r5sleep --allow"
	out=$(r5sleep --wake 5 2>&1) || bad "no sleep after --allow: $out"
	say "sleep allowed again ok"
	sync
	[ $fail = 0 ] && say "sleep part 3 ok"
	say "done"
	exit 0
fi

NVME=/dev/disk/nvme/0/raw
VIRTIO=$(ls -d /dev/disk/virtual/virtio_block/*/raw 2> /dev/null | head -1)
USB=$(ls -d /dev/disk/usb/*/0/raw 2> /dev/null | head -1)
say "sleep disks: $NVME $VIRTIO $USB"
for disk in "$NVME" "$VIRTIO" "$USB"; do
	[ -e "$disk" ] || bad "a disk is missing"
done
say "sleep network: $(ls /dev/net 2> /dev/null | tr '\n' ' ')"
say "sleep processors: $(sysinfo -cpu 2> /dev/null | grep -c 'CPU #')"

dd if=/dev/urandom of=/tmp/pattern bs=64k count=128 2> /dev/null
SUM=$(sha256sum < /tmp/pattern)

# Writes the pattern and reads it back until /tmp/stop is there
load() {
	name=$1
	target=$2
	n=0
	while [ ! -e /tmp/stop ]; do
		if ! dd if=/tmp/pattern of="$target" bs=64k conv=notrunc \
				2> /tmp/load-$name.txt; then
			say "sleep FAIL $name write: $(tail -1 /tmp/load-$name.txt)"
			touch /tmp/load-failed
		fi
		if [ "$(dd if="$target" bs=64k count=128 2> /dev/null \
				| sha256sum)" != "$SUM" ]; then
			say "sleep FAIL $name reads back something else"
			touch /tmp/load-failed
		fi
		n=$((n + 1))
	done
	say "sleep load $name: $n times written and read back"
}

rm -f /tmp/stop /tmp/load-failed
load nvme "$NVME" &
load virtio "$VIRTIO" &
load usb "$USB" &
load boot /boot/system/var/log/sleep-test-file &

round=1
while [ $round -le $ROUNDS ]; do
	before=$(date +%s)
	if out=$(r5sleep --wake 5 2>&1); then
		took=$(($(date +%s) - before))
		# the clock has to have gone on during the sleep
		if [ $took -lt 4 ] || [ $took -gt 60 ]; then
			bad "round $round: the clock went on $took s"
		fi
		say "sleep round $round ok, $took s"
	else
		bad "round $round: $out"
	fi
	sleep 3
	# the e1000e card and the virtio card, each on its own network
	for host in 10.0.2.2 10.0.3.2; do
		if ping -c 3 $host > /tmp/ping.txt 2>&1; then
			say "sleep round $round network $host ok"
		else
			bad "round $round: no network $host: $(tail -1 /tmp/ping.txt)"
		fi
	done
	[ $round = 1 ] && say "shot sleep-1"
	round=$((round + 1))
done
say "shot sleep-$ROUNDS"
touch /tmp/stop
wait
[ -e /tmp/load-failed ] && fail=1
[ -e /boot/system/var/log/r5-sleep-mark ] && bad "the mark is still there"
[ $fail = 0 ] && say "sleep part 1 ok"

# --- a program that needs 20 s
fail=0
r5sleep --watch 20 > /tmp/watch.txt 2>&1 &
watcher=$!
sleep 2
before=$(date +%s)
out=$(r5sleep --wake 5 2>&1) || bad "with a slow program: $out"
took=$(($(date +%s) - before))
[ $took -lt 9 ] && bad "the slow program got no time ($took s)"
[ $took -gt 45 ] && bad "the slow program held the sleep up ($took s)"
sleep 20
grep -q "will sleep" /tmp/watch.txt || bad "the program heard no will sleep"
grep -q "did wake: slept" /tmp/watch.txt || bad "the program heard no did wake"
kill $watcher 2> /dev/null
[ $fail = 0 ] && say "sleep part 2 ok, $took s"

# --- a wake that fails: the host resets the computer while it sleeps
touch "$STAGE"
sync
say "sleep reset"
out=$(r5sleep 2>&1)
bad "came back without a reset: $out"
rm -f "$STAGE"
say "done"
