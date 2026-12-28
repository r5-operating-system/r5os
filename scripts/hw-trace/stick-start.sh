#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Starts a recording by itself, so that nobody has to type a command.
# make-laptop-stick.sh puts it on R5TRACE as start.sh and adds the start menu
# entries. The live system runs what "script=" on the kernel line names, after
# it has logged in on the first console; "r5words=" holds the words for
# capture-laptop.sh, with commas for spaces.
#
# R5TRACE:/start-<amd|intel>-<first step>.txt remembers each start: "run" with
# the directory and the words, and "done" when the recording was complete. After
# a start that hung, the next one leaves out the part where it hung.
set -u
MNT=${R5MNT:-/mnt}

if grep -q GenuineIntel /proc/cpuinfo; then M=intel; else M=amd; fi
WORDS=$(sed -n 's/.*r5words=\([^ ]*\).*/\1/p' /proc/cmdline | tr , ' ')
WORDS=${WORDS:-only video}

say() { printf '\n>>> %s\n' "$*"; }

off() {
	say "The computer turns itself off in $1 seconds. Then take the stick out."
	echo "    (Press Enter to keep it on.)"
	if read -r -t "$1" _; then
		say "It stays on. To turn it off, type: poweroff"
		exit 0
	fi
	poweroff
	exit 0
}

stay() {
	say "$*"
	say "Take a photo of this screen. To turn the computer off, type: poweroff"
	exit 1
}

# The word that leaves out the part in which the start before this one hung.
# Its last save is in last-save.txt; without one, or with
# "inventory", it hung while the driver was loaded with every register recorded.
word_for() {
	local last
	last="($(cat "$1/last-save.txt" 2>/dev/null))"
	case $last in
		'()'|'(inventory)') echo notrace ;;
		*'before 2-first)'*) echo notrace ;;
		*'before 3-sleep)'*) echo nosuspend noplaysleep ;;
		*'before 4-after-sleep)'*) echo nosuspend ;;
		*'(video trace)'*|*'(video files,'*) echo notrace nofiles ;;
		*'(video speed)'*|*'(video streams,'*) echo notrace nofiles nostreams ;;
		*'(video streams)'*|*'(video, before the sleep'*)
			# On AMD one part comes after this sleep.
			[ $M = amd ] && echo notrace nofiles nostreams noplaysleep || echo all ;;
		*'(video, before direct)'*|*'(video)'*) echo all ;;
		*) echo unknown ;;
	esac
}

mountpoint -q "$MNT" || mount -L R5TRACE "$MNT" \
	|| stay "The data part of the stick (R5TRACE) was not found."

say "R5 recording on the $M laptop: $WORDS"
set -- $WORDS
LOG=$MNT/start-$M-${2:-all}.txt
if grep -q '^done' "$LOG" 2>/dev/null; then
	say "This recording is already complete on this computer."
	off 60
fi

if [ "${2:-}" = video ] && grep -q '^run' "$LOG" 2>/dev/null; then
	read -r _ dir before <<< "$(grep '^run' "$LOG" | tail -1)"
	add=$(word_for "$MNT/$dir")
	case $add in
		all)
			say "Everything but the very last test was saved. That is enough."
			echo "done, hung after the last part" >> "$LOG"
			sync
			off 60 ;;
		unknown) stay "The start before this one stopped at a place this script does not know ($dir)." ;;
	esac
	new=$before
	for w in $add; do
		case " $new " in *" $w "*) ;; *) new="$new $w" ;; esac
	done
	[ "$new" = "$before" ] \
		&& stay "It hung twice at the same place ($dir). Another try does not help."
	WORDS=$new
	say "The start before this one did not finish. This time without: $add"
fi

# Half a battery is enough; the sleeps and the measurements need no charger.
if [ "${2:-}" = video ]; then
	level=$(cat /sys/class/power_supply/BAT*/capacity 2>/dev/null | head -1)
	[ -n "$level" ] && echo "Battery: $level %"
	left=60
	while [ $left -gt 0 ] && [ "${level:-0}" -ge 40 ] \
			&& grep -qx 1 /sys/class/power_supply/A*/online 2>/dev/null; do
		printf '\r>>> Take the charger out. It goes on by itself in %2d s. ' $left
		read -r -t 1 _ && break
		left=$((left - 1))
	done
	say "You do not have to do anything now. It takes about 15 minutes."
	echo "    The screen goes dark a few times for about half a minute."
	echo "    Dark for more than 3 minutes, or nothing new for 10 minutes:"
	echo "    hold the power button for 10 seconds and start the stick again."
	sleep 10
fi

n=1
while [ -e "$MNT/out-laptop-$M-$n" ]; do n=$((n + 1)); done
echo "run out-laptop-$M-$n $WORDS" >> "$LOG"
sync
# Without quotes: each word is an argument.
bash "$MNT/laptop.sh" $WORDS
status=$?

mountpoint -q "$MNT" || mount -L R5TRACE "$MNT"
if [ $status -ne 0 ] \
		|| ! grep -qx end "$MNT/out-laptop-$M-$n/last-save.txt"; then
	stay "The recording stopped before the end. What was saved is on the stick."
fi
if [ "${2:-}" = video ] && grep -aqs 'did not start:\|^modprobe .* failed' \
		"$MNT/out-laptop-$M-$n/video/parts.txt" \
		&& ! grep -aqs '^direct:' "$MNT/out-laptop-$M-$n/video/parts.txt"; then
	# There is no picture any more to say it on.
	echo "failed: the graphics driver did not start" >> "$LOG"
	sync
	umount "$MNT"
	off 30
fi
echo "done $(date -u)" >> "$LOG"
sync
umount "$MNT"
say "The recording is complete and on the stick."
off 30
