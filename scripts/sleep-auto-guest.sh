#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The computer goes to sleep by itself (docs/POWER.md, section 6, "When it sleeps
# by itself"), for scripts/qemu-stability-tests.py with STAB_SLEEP=auto. This one
# file is both STAB_GUEST and STAB_ROOT. It never calls r5sleep. The shortest
# time that the power service takes is 5 minutes, so there are two boots, which
# may run next to each other:
#
#  with STAB_SLEEP_SETTINGS="automatic true", about 8 minutes:
#   timer   sound plays first. The 5 minutes start when the mixer lets go, about
#           a minute after the sound, and then the computer sleeps
#   sound   after that wake the time is long over: the syslog has to say that a
#           program, here the mixer, keeps it awake
#   button  the power button puts it to sleep, also while the sound holds it
#  without it, about 6 minutes:
#   off     nobody uses it for longer than 5 minutes, and it stays awake
#   hold    then "automatic true" is added while a program of the session holds
#           it: awake, and the syslog says why
#
# With "s0ix test" in the settings all sleeps are S0ix. The host wakes the
# computer, without a key or the mouse. A sleep that this script did not announce
# is a failure there. QEMU has no lid.
#
# Every line for the host starts with "stab:". A line with FAIL is a failure.
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
SETTINGS=/boot/system/settings/kernel/drivers/sleep
LIMIT=300	# sleep_on_ac 5, which the harness wrote

# --- the session (STAB_GUEST gets the seconds of the stress test): programs of
# the person on screen, when the other half asks for them
if [ $# -gt 0 ]; then
	say "start"
	# Root made these files, and in /tmp only root can remove them.
	sounds=1
	holds=1
	while :; do
		if [ -e /tmp/auto-sound$sounds ]; then
			sounds=$((sounds + 1))
			media_client play /boot/home/users/user/noise.wav \
				> /tmp/auto-sound.txt 2>&1
		elif [ -e /tmp/auto-hold$holds ]; then
			holds=$((holds + 1))
			powerhold awake 40 "sleep test" > /tmp/auto-hold.txt 2>&1
		fi
		sleep 1
	done
fi

# --- root (STAB_ROOT)
fail=0
bad() { say "sleep FAIL $*"; fail=1; }
passed() { [ $fail = 0 ] && say "sleep auto $1 ok"; fail=0; }

# How often the syslog has this text
logged() {
	cat /boot/system/var/log/syslog.old /boot/system/var/log/syslog \
		2> /dev/null | grep -c "$1"
}

# Waits until the syslog has $1 more often than $2, at most $3 seconds
wait_logged() {
	waited=0
	while [ "$(logged "$1")" -le "$2" ]; do
		[ $waited -ge "$3" ] && return 1
		sleep 1
		waited=$((waited + 1))
	done
	return 0
}

held() { powerhold --list 2> /dev/null | grep -q "$1"; }

# Waits until a hold with the reason $1 is there, at most $2 seconds
wait_held() {
	waited=0
	while ! held "$1"; do
		[ $waited -ge "$2" ] && return 1
		sleep 1
		waited=$((waited + 1))
	done
	return 0
}

UNUSED="going to sleep: nobody uses the computer"
ASKED="going to sleep: asked for"
KEPT="a program keeps it awake"
WOKE="power_daemon: slept and woke"
sleeps() { logged "power_daemon: going to sleep"; }

# After an announced sleep: says why when the computer stayed awake
woke() {
	wait_logged "$WOKE" "$1" 60 && return
	bad "$2: it did not sleep: $(cat /boot/system/var/log/syslog \
		| grep 'power_daemon: stayed awake\|power_daemon: staying awake' \
		| tail -1)"
	say "sleep then nothing"
}

tries=0
while ! ps | grep -q '/Deskbar$\|/Deskbar ' && [ $tries -lt 300 ]; do
	sleep 1
	tries=$((tries + 1))
done
sleep 10

if grep -q '^automatic true' $SETTINGS; then
	# --- timer
	touch /tmp/auto-sound1
	wait_held "Playing sound" 60 || bad "the mixer does not hold: \
$(cat /tmp/auto-sound.txt)"
	unused=$(logged "$UNUSED")
	count=$(logged "$WOKE")
	waited=0
	while held "Playing sound" && [ $waited -lt 150 ]; do
		sleep 1
		waited=$((waited + 1))
	done
	[ $waited -ge 150 ] && bad "the mixer still holds after 150 s"
	before=$(date +%s)
	say "sleep then wake"
	if wait_logged "$UNUSED" "$unused" $((LIMIT + 60)); then
		took=$(($(date +%s) - before))
		# The service looks every 5 s. The time it slept may be in this.
		if [ $took -lt $((LIMIT - 10)) ] || [ $took -gt $((LIMIT + 45)) ]
		then
			bad "timer: asleep $took s after the sound"
		fi
		woke "$count" timer
		say "sleep auto timer: $took s after the hold of the sound"
	else
		bad "timer: awake after $((LIMIT + 60)) s"
		say "sleep then nothing"
	fi
	passed timer

	# --- sound: nobody touched the computer, so the time is still over
	sleep 5
	count=$(sleeps)
	kept=$(logged "$KEPT")
	touch /tmp/auto-sound2
	wait_held "Playing sound" 60 || bad "the mixer does not hold after the wake"
	wait_logged "$KEPT" "$kept" 20 \
		|| bad "sound: the syslog does not say that a program keeps it awake"
	[ "$(sleeps)" = "$count" ] || bad "sound: it went to sleep"
	passed sound

	# --- button
	held "Playing sound" || bad "button: the sound no longer holds"
	asked=$(logged "$ASKED")
	count=$(logged "$WOKE")
	say "sleep then wake"
	say "press power"
	if wait_logged "$ASKED" "$asked" 20; then
		woke "$count" button
	else
		bad "button: $(cat /boot/system/var/log/syslog \
			| grep 'power_daemon: power button' | tail -1)"
		say "sleep then nothing"
	fi
	# QEMU says that the power button woke it. That is no second press.
	sleep 12
	[ "$(logged "$ASKED")" = $((asked + 1)) ] \
		|| bad "button: $(($(logged "$ASKED") - asked)) sleeps for one press"
	passed button
else
	# --- off
	count=$(sleeps)
	sleep $((LIMIT + 20))
	[ "$(sleeps)" = "$count" ] || bad "off: it went to sleep"
	passed off

	# --- hold
	kept=$(logged "$KEPT")
	touch /tmp/auto-hold1
	if wait_held "sleep test" 15; then
		echo "automatic true" >> $SETTINGS
		wait_logged "$KEPT" "$kept" 20 \
			|| bad "hold: the syslog does not say that a program keeps it awake"
		sleep 10
		held "sleep test" || bad "hold: it ended too early for this test"
		[ "$(sleeps)" = "$count" ] || bad "hold: it went to sleep"
	else
		bad "hold: the program does not hold: $(cat /tmp/auto-hold.txt)"
	fi
	passed hold
fi
say "done"
