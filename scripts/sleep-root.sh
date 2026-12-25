#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# STAB_ROOT of the sleep test (docs/POWER.md, section 6), for
# scripts/qemu-stability-tests.py with STAB_SLEEP. Runs as root.
#
#  0. multicast addresses added and removed while packets come in: the network
#     cards go on receiving (the network programs do that after every wake)
#  1. a sleep with no sound playing; a sound that starts after it has to be
#     heard. Then ten times: sleep, and wake by the clock after 5 s, with every
#     disk busy, that sound playing, and a file read from an archive that is in
#     another archive: both are mounted, and their file systems are programs;
#     then four sleeps that the driver r5_sleep_test stops, each at another
#     step: the computer stays awake, says why, and everything works (part 4)
#  2. a program that does not get ready: the sleep goes on after 5 s
#  3. a sleep the computer does not wake from (the host takes its power away):
#     after the next start sleep is off, until r5sleep --allow
#  5. only with "s0ix test" in the settings of the sleep
#     (STAB_SLEEP_SETTINGS): all sleeps are then S0ix. The host presses the
#     power button and a key, which wake the computer, and then moves the mouse
#     and plugs in a device, which do not: the clock wakes it after those
#
# Every line for the host starts with "stab:". A line with FAIL is a failure.
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
STAGE=/boot/system/var/log/sleep-test-stage
ROUNDS=10
SETTINGS=/boot/system/settings/kernel/drivers/sleep
S0IX=
grep -q '^s0ix test' $SETTINGS && S0IX=1

fail=0
bad() { say "sleep FAIL $*"; fail=1; }

# The desktop first: the sleep has to stop a working session.
tries=0
while ! ps | grep -q '/Deskbar$\|/Deskbar ' && [ $tries -lt 300 ]; do
	sleep 1
	tries=$((tries + 1))
done
sleep 15

# --- after the power went in part 3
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
# One of these is on a port of the computer, the other behind two hubs.
USB=$(ls -d /dev/disk/usb/*/0/raw 2> /dev/null | sed -n 1p)
USB2=$(ls -d /dev/disk/usb/*/0/raw 2> /dev/null | sed -n 2p)
say "sleep disks: $NVME $VIRTIO $USB $USB2"
for disk in "$NVME" "$VIRTIO" "$USB" "$USB2"; do
	[ -e "$disk" ] || bad "a disk is missing"
done
say "sleep network: $(ls /dev/net 2> /dev/null | tr '\n' ' ')"
say "sleep processors: $(sysinfo -cpu 2> /dev/null | grep -c 'CPU #')"

# Two patterns in turn: a write that got lost reads back as the other one
for i in 0 1; do
	dd if=/dev/urandom of=/tmp/pattern$i bs=64k count=128 2> /dev/null
	sha256sum < /tmp/pattern$i > /tmp/sum$i
done

# Writes a pattern and reads it back until /tmp/stop is there, or until the
# first failure. /tmp/load-NAME.count has the number of times that went well.
load() {
	name=$1
	target=$2
	n=0
	why=
	while [ ! -e /tmp/stop ] && [ -z "$why" ]; do
		i=$((n % 2))
		if ! dd if=/tmp/pattern$i of="$target" bs=64k conv=notrunc \
				2> /tmp/load-$name.txt; then
			why="write: $(tail -1 /tmp/load-$name.txt)"
		elif [ "$(dd if="$target" bs=64k count=128 \
				2> /tmp/load-$name.txt | sha256sum)" \
				!= "$(cat /tmp/sum$i)" ]; then
			why="reads back something else: $(tail -1 /tmp/load-$name.txt)"
		else
			n=$((n + 1))
			echo $n > /tmp/load-$name.new
			mv /tmp/load-$name.new /tmp/load-$name.count
		fi
	done
	if [ -n "$why" ]; then
		say "sleep FAIL $name $why"
		touch /tmp/load-$name.failed /tmp/load-failed
	fi
	say "sleep load $name: $n times written and read back"
}

# Mounts an archive as the mount server does, but with a file system program of
# its own: mount_archive FILE FOLDER NAME
mount_archive() {
	mkdir -p "$2"
	mount -t userlandfs -ro -p "archivefs:$3 $(id -u user) $(id -g user) \
$(stat -c '%d %i' "$1") $1" "$2" 2>&1
}

# Reads the first pattern from the inner archive, like load()
load_archive() {
	n=0
	why=
	while [ ! -e /tmp/stop ] && [ -z "$why" ]; do
		if [ "$(sha256sum < /tmp/inner/pattern0 2> /tmp/load-archive.txt)" \
				!= "$(cat /tmp/sum0)" ]; then
			why="reads something else: $(tail -1 /tmp/load-archive.txt)"
		else
			n=$((n + 1))
			echo $n > /tmp/load-archive.new
			mv /tmp/load-archive.new /tmp/load-archive.count
		fi
	done
	if [ -n "$why" ]; then
		say "sleep FAIL archive $why"
		touch /tmp/load-archive.failed /tmp/load-failed
	fi
	say "sleep load archive: $n times read"
}

# Whether each disk is written and read back again. The time that runs now may
# have begun before the sleep, so it has to be the second one from here.
disks_work() {
	broken=
	for name in nvme virtio usb usb2 boot archive; do
		want=$(($(cat /tmp/load-$name.count 2> /dev/null || echo 0) + 2))
		waited=0
		while [ ! -e /tmp/load-$name.failed ] && [ $waited -lt 60 ] \
				&& [ "$(cat /tmp/load-$name.count 2> /dev/null || echo 0)" \
					-lt $want ]; do
			sleep 1
			waited=$((waited + 1))
		done
		if [ -e /tmp/load-$name.failed ] || [ $waited -ge 60 ]; then
			broken="$broken $name"
		fi
	done
	[ -z "$broken" ]
}

# r5sleep succeeds when the computer slept, also when a device stayed away. It
# then says "slept and woke, but ...".
all_back() {
	case "$1" in
		*", but "*) return 1 ;;
	esac
	return 0
}

# How often HD Audio finished a buffer after a wake. The driver only says so when
# a sound was playing as the sleep began: on a desktop where nothing has played,
# its stream stands still. The media server plays on this card: it takes the one
# named "HD Audio" when nobody chose another, not the sound card on USB.
sound_wakes() {
	cat /boot/system/var/log/syslog.old /boot/system/var/log/syslog \
		2> /dev/null | grep -c "hda: the sound runs again after the sleep"
}

stream_starts() {
	cat /boot/system/var/log/syslog.old /boot/system/var/log/syslog \
		2> /dev/null | grep -c "hda_stream_start()"
}

# The host listens to what the card plays, for 5 s after this line.
sound_plays() {
	say "sound plays $1"
	sleep 7
}

# The first sound: with one processor it took more than 10 s to start. The host
# listens for 20 s.
sound_starts() {
	waited=0
	while [ "$(stream_starts)" -le "$2" ]; do
		if [ $waited -ge 60 ]; then
			bad "the sound card did not start for the sound $1"
			return
		fi
		sleep 1
		waited=$((waited + 1))
	done
	say "sound starts $1"
	sleep 22
}

no_sound() {
	say "no sound $1"
	sleep 7
}

# $1: which round, $2: what sound_wakes() said before it
sound_works() {
	waited=0
	while [ "$(sound_wakes)" -le "$2" ]; do
		if [ $waited -ge 30 ]; then
			bad "$1: the sound did not go on after the wake"
			return
		fi
		sleep 1
		waited=$((waited + 1))
	done
	say "sleep $1 sound ok"
	sound_plays "$1"
}

# The other devices behind the hub are added again after a wake, as if they were
# plugged in. That may take a while; the network card also needs an address.
usb_devices_work() {
	waited=0
	while [ $waited -lt 60 ]; do
		away=
		ping -c 1 10.0.4.2 > /tmp/ping.txt 2>&1 || away="$away network"
		ls /dev/audio/hmulti/usb/* > /dev/null 2>&1 || away="$away sound"
		ls /dev/ports/usb* > /dev/null 2>&1 || away="$away serial"
		if [ -z "$away" ]; then
			say "sleep $1 usb network, sound and serial ok, after $waited s"
			return
		fi
		sleep 1
		waited=$((waited + 1))
	done
	bad "$1: these USB devices do not work:$away"
}

# the e1000e card and the virtio card, each on its own network
CARDS="ipro1000/0:10.0.2.2 virtio/0:10.0.3.2"

# When a network does not answer, the log gets the state of the card, and the
# result of a second try. That one does not make it good.
networks_work() {
	for entry in $CARDS; do
		host=${entry#*:}
		card=/dev/net/${entry%:*}
		if ping -c 3 $host > /tmp/ping.txt 2>&1; then
			say "sleep $1 network $host ok"
			continue
		fi
		bad "$1: no network $host: $(tail -1 /tmp/ping.txt)"
		{
			ifconfig $card
			route list
		} > /tmp/network.txt 2>&1
		while IFS= read -r line; do
			say "sleep $1 network: $line"
		done < /tmp/network.txt
		sleep 10
		ping -c 3 $host > /tmp/ping.txt 2>&1
		say "sleep $1 network $host, 10 s later: $(tail -1 /tmp/ping.txt)"
		ifconfig $card 2>&1 | grep 'Receive\|Transmit' > /tmp/network.txt
		while IFS= read -r line; do
			say "sleep $1 network, 10 s later: $line"
		done < /tmp/network.txt
	done
}

# --- multicast addresses while packets come in
for entry in $CARDS; do
	/boot/home/users/user/stabtests/multicast_ping_test ${entry#*:} 100 \
		> /tmp/multicast.txt 2>&1 \
		|| bad "multicast on ${entry%:*}: exit $?"
	while IFS= read -r line; do say "sleep $line"; done < /tmp/multicast.txt
done
[ $fail = 0 ] && say "sleep part 0 ok"
fail=0

usb_devices_work "before the first sleep:"

rm -f /tmp/stop /tmp/load-*
load nvme "$NVME" &
load virtio "$VIRTIO" &
load usb "$USB" &
load usb2 "$USB2" &
load boot /boot/system/var/log/sleep-test-file &

# The outer one is mounted first, so it has to stop last.
archives=/boot/system/var/log/sleep-test-archives
rm -rf $archives
mkdir -p $archives
tar -C /tmp -cf $archives/inner.tar pattern0 \
	&& tar -C $archives -cf $archives/outer.tar inner.tar \
	&& chown -R user $archives || bad "the archives were not made"
out=$(mount_archive $archives/outer.tar /tmp/outer sleep1) \
	|| bad "the outer archive: $out"
out=$(mount_archive /tmp/outer/inner.tar /tmp/inner sleep2) \
	|| bad "the inner archive: $out"
load_archive &

# Nothing has played since the start. The sound starts after the wake.
no_sound "before the first sleep"
out=$(r5sleep --wake 5 2>&1) || bad "with no sound playing: $out"
all_back "$out" || bad "with no sound playing: $out"
no_sound "after a sleep without"
starts=$(stream_starts)
touch /tmp/sound-go	# scripts/sleep-guest.sh plays it
sound_starts "that started after the wake" "$starts"

round=1
while [ $round -le $ROUNDS ]; do
	sounds=$(sound_wakes)
	before=$(date +%s)
	if out=$(r5sleep --wake 5 2>&1); then
		took=$(($(date +%s) - before))
		# the clock has to have gone on during the sleep
		if [ $took -lt 4 ] || [ $took -gt 60 ]; then
			bad "round $round: the clock went on $took s"
		elif ! all_back "$out"; then
			bad "round $round: $out"
		elif ! disks_work; then
			bad "round $round: not written and read back after the wake:$broken"
		else
			say "sleep round $round ok, $took s"
		fi
	else
		bad "round $round: $out"
	fi
	sleep 3
	networks_work "round $round"
	usb_devices_work "round $round"
	sound_works "round $round" "$sounds"
	[ $round = 1 ] && say "shot sleep-1"
	round=$((round + 1))
done
say "shot sleep-$ROUNDS"
[ -e /tmp/load-failed ] && fail=1
[ -e /boot/system/var/log/r5-sleep-mark ] && bad "the mark is still there"
[ $fail = 0 ] && say "sleep part 1 ok"

# --- a sleep that is stopped, while the disks are still busy
# Each needs the reason in $2, and leaves everything as it was.
stopped_sleep() {
	echo "$1" > "$TEST" || bad "$1: the test driver does not take it"
	before=$(date +%s)
	if out=$(r5sleep --wake 5 2>&1); then
		bad "$1: slept"
	else
		case "$out" in
			*"$2"*) ;;
			*) bad "$1: wrong reason: $out" ;;
		esac
	fi
	took=$(($(date +%s) - before))
	# The late one gets 20 s, and the programs at most 5.
	[ $took -gt 45 ] && bad "$1: stopped after $took s"
	echo off > "$TEST"
	[ -e /boot/system/var/log/r5-sleep-mark ] && bad "$1: the mark is there"
	disks_work || bad "$1: not written and read back after it:$broken"
	networks_work "$1"
	sound_plays "after $1"
	say "sleep $1 stopped after $took s: $out"
}

fail=0
ls /dev/misc > /dev/null	# finds the driver
TEST=/dev/misc/r5_sleep_test
if [ -e "$TEST" ]; then
	# The driver counts from the start, so also the sleeps of part 1.
	set -- $(cat "$TEST")
	expected="hook $(($2 + 3)) $(($3 + 3)) tree $(($5 + 2)) $(($6 + 2))"
	say "sleep counts before the stopped ones: $*"
	stopped_sleep refuse "the test driver refuses"
	stopped_sleep hook "the test hook did not go to sleep"
	stopped_sleep tree "r5_sleep_test/tree_v1 did not go to sleep"
	stopped_sleep late "r5_sleep_test/tree_v1 did not go to sleep"
	# It falls asleep after its limit and is then woken; no sleep before that.
	sleep 5
	sounds=$(sound_wakes)
	out=$(r5sleep --wake 5 2>&1) || bad "no sleep after the stopped ones: $out"
	all_back "$out" || bad "after the stopped ones: $out"
	disks_work || bad "after the stopped ones, not written and read back:$broken"
	networks_work "after the stopped ones"
	usb_devices_work "after the stopped ones"
	sound_works "after the stopped ones" "$sounds"
	# hook: asleep for tree and late and the last one; tree: for the last two
	counts=$(cat "$TEST")
	[ "$counts" = "$expected" ] \
		|| bad "slept and woke: $counts, not $expected"
else
	bad "the driver r5_sleep_test is not there"
fi
touch /tmp/stop /tmp/sound-stop
wait

# A program that asks about a volume (fs_stat_dev()) holds its root folder until
# the file system answers, and Tracker asks about all of them when one is
# unmounted. So "busy" is tried again. What a sleep left behind does not go away.
unmount_soon() {
	tries=0
	while ! out=$(unmount "$1" 2>&1); do
		tries=$((tries + 1))
		if [ $tries -ge 20 ]; then
			bad "$1 was not unmounted in 10 s: $out"
			return
		fi
		sleep 0.5
	done
	[ $tries -gt 0 ] && say "sleep $1 was busy, unmounted after $tries more"
}
unmount_soon /tmp/inner
unmount_soon /tmp/outer
[ -e /tmp/load-failed ] && fail=1
[ $fail = 0 ] && say "sleep part 4 ok"

# --- what wakes a computer that is still on
# The last line that the kernel wrote after a wake from S0ix.
last_wake() {
	sleep 3		# until the syslog has it
	cat /boot/system/var/log/syslog.old /boot/system/var/log/syslog \
		2> /dev/null | grep "sleep: S0ix: rested" | tail -1
}

# $1: what the host does once it sleeps, $2: seconds until the clock wakes it,
# $3: what has to have woken it, $4 and $5: the time it may take
idle_wake() {
	say "sleep then $1"
	before=$(date +%s)
	out=$(r5sleep --wake "$2" 2>&1) || bad "$1: $out"
	took=$(($(date +%s) - before))
	all_back "$out" || bad "$1: $out"
	line=$(last_wake)
	case "$line" in
		*"woken by the $3,"*) ;;
		*) bad "$1: not woken by the $3: $line" ;;
	esac
	if [ $took -lt "$4" ] || [ $took -gt "$5" ]; then
		bad "$1: slept $took s"
	fi
	say "sleep $1 done after $took s"
}

if [ -n "$S0IX" ]; then
	fail=0
	idle_wake "press power" 28 "power button" 1 24
	idle_wake "press key" 28 "keyboard" 1 24
	idle_wake "other events" 15 "clock" 14 40
	case "$line" in
		*"after 0 other events"*) bad "no other event came by: $line" ;;
	esac
	networks_work "after the wakes"
	[ $fail = 0 ] && say "sleep part 5 ok"
fi

# --- a program that needs 20 s
fail=0
r5sleep --watch 20 > /tmp/watch.txt 2>&1 &
watcher=$!
sleep 2
before=$(date +%s)
out=$(r5sleep --wake 5 2>&1) || bad "with a slow program: $out"
took=$(($(date +%s) - before))
all_back "$out" || bad "with a slow program: $out"
[ $took -lt 9 ] && bad "the slow program got no time ($took s)"
[ $took -gt 45 ] && bad "the slow program held the sleep up ($took s)"
sleep 20
grep -q "will sleep" /tmp/watch.txt || bad "the program heard no will sleep"
grep -q "did wake: slept" /tmp/watch.txt || bad "the program heard no did wake"
kill $watcher 2> /dev/null
[ $fail = 0 ] && say "sleep part 2 ok, $took s"

# --- a wake that fails: the host takes the power away while it sleeps
touch "$STAGE"
sync
say "sleep power off"
out=$(r5sleep 2>&1)
bad "came back with the power on: $out"
rm -f "$STAGE"
say "done"
