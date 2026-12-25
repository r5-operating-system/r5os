#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# STAB_GUEST of the sleep test: the desktop is there, scripts/sleep-root.sh
# does the rest. Only the sound is played here, because it is a program of the
# session: when sleep-root.sh makes /tmp/sound-go, until it makes
# /tmp/sound-stop. After the start of part 3 both are there, and nothing plays.
echo "stab: start" > /dev/dprintf

# The harness made the file: 30 s of noise.
play() {
	while [ ! -e /tmp/sound-stop ]; do
		media_client play /boot/home/users/user/noise.wav \
			> /tmp/sound-$1.txt 2>&1 || sleep 1
	done
}

while [ ! -e /tmp/sound-go ]; do
	sleep 1
done
# Two of them, half a file apart: when one ends, the other still plays.
play 1 &
sleep 15
play 2 &
wait
