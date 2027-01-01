#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The installer's account checks in QEMU (#5047, PR #5303), the guest side
# of scripts/qemu-installer-account.py. Runs as root from a system launch
# job, before Sign in. The host plants it, with the job, in
# /boot/system/settings/trtest-installer of its own copy of the raw image,
# so the install copies it to the new disk and it runs there too. Three
# modes:
#
#   install  (medium, no stop-after file): starts the Installer with its
#            test switch (R5_INSTALLER_TEST, the choices file the host
#            planted, mode 0600), waits for "Install: done" and says
#            "installed".
#   stop     (medium, with a stop-after file): the same, but says "stop"
#            as soon as the copy has put the medium's passwd on the new
#            disk (plus stop-after seconds, 0 by default) and a sync,
#            while the copy still runs; the host then stops QEMU at once,
#            like a power cut. The whole install takes about 13 s in QEMU with KVM (the
#            copy 8 s), so the guest watches the target, not the clock.
#   installed (no live-medium marker): the new disk. Checks the shadow
#            file, lets the host press Enter on an empty password, then
#            asks the host to type the password, and checks that the
#            desktop starts.
#
# Every line for the host starts with "trtest:" and goes to /dev/dprintf
# (the serial port), so nothing depends on this disk being synced. The
# password is never read, printed or logged here: only the Installer reads
# the choices file, and the host types the password at Sign in.

dir=/boot/system/settings/trtest-installer
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { say "note $*"; }
fails=0
pass() { note "PASS $*"; }
fail() { note "FAIL $*"; fails=$((fails + 1)); }
running() { ps 2> /dev/null | grep -v grep | grep -q "$1"; }
log=/boot/system/var/log/r5-installer.log
# Installer log lines with these words; the log never holds a password.
logline() { grep -- "$1" "$log" 2> /dev/null | tail -1; }

if [ "$(id -u)" != 0 ]; then
	exit 0
fi
login=$(cat "$dir/login" 2> /dev/null)
# Each image copy starts once. A second start of the medium means the
# install ended and the Installer restarted the machine before the test
# said "stop" (the lead's stop runs of 13 Dec). The mark is in
# system/var/log, which the install copies empty, so the new disk's own
# first start is not taken for a second one.
started=/boot/system/var/log/trtest-installer.started
if [ -e /boot/system/settings/r5-live-medium ] && [ -e "$started" ]; then
	say start
	fail "medium: started a second time; the install ended and restarted the machine before the stop"
	say "done $fails"
	exit 1
fi
: > "$started"
sync
say start

# Each folder's mode, owner and group, as "<octal> <uid> <gid>".
modes() {
	for folder in /boot/system /boot/system/settings \
			/boot/system/settings/etc; do
		say "mode $1 ${folder#/boot/} $(stat -c '%a %u %g' "$folder")"
	done
	say "mode $1 system/settings/etc/shadow \
$(stat -c '%a %u %g' /boot/system/settings/etc/shadow)"
}

if [ ! -e /boot/system/settings/r5-live-medium ]; then
	# --- installed: the new disk ---
	note "mode installed, id: $(id)"
	shadow=/boot/system/settings/etc/shadow
	modes installed
	if [ "$(stat -c '%a %u' "$shadow")" = "600 0" ]; then
		pass "installed: shadow is mode 600, root's"
	else
		fail "installed: shadow is $(stat -c '%a %u' "$shadow")"
	fi
	empty=$(awk -F: 'NF >= 2 && $2 == "" { n++ } END { print n + 0 }' \
		"$shadow")
	if [ "$empty" = 0 ]; then
		pass "installed: no account without a password"
	else
		fail "installed: $empty accounts without a password"
	fi
	# Only whether the field is an Argon2id hash; never the field itself.
	if awk -F: -v u="$login" '$1 == u && $2 ~ /^\$argon2id\$/ { found = 1 }
			END { exit !found }' "$shadow"; then
		pass "installed: $login has a password hash"
	else
		fail "installed: $login has no password hash"
	fi

	# The language screen may come once; Enter takes the language shown.
	i=0
	while [ $i -lt 120 ] && ! running Login; do
		if running FirstBootPrompt; then
			say "shot firstboot"
			say "key ret"
			sleep 8
		fi
		sleep 2
		i=$((i + 1))
	done
	if ! running Login; then
		fail "installed: Sign in did not start"
		say "shot no-signin"
		say "done $fails"
		exit 1
	fi
	sleep 15
	say "shot signin"

	# Enter with an empty password must not start the desktop.
	say "key ret"
	sleep 15
	say "shot after-empty"
	if running Tracker; then
		fail "installed: Enter with an empty password started the desktop"
	else
		pass "installed: an empty password does not sign in"
	fi

	# The host types the password it planted for the installer.
	say password
	i=0
	while [ $i -lt 60 ] && ! running Tracker; do
		sleep 2
		i=$((i + 1))
	done
	sleep 10
	say "shot desktop"
	if running Tracker; then
		pass "installed: $login signed in with the chosen password"
	else
		fail "installed: no desktop after the password"
	fi
	if [ -d "/boot/home/users/$login" ]; then
		pass "installed: home /boot/home/users/$login is there"
	else
		fail "installed: no /boot/home/users/$login"
	fi
	say "done $fails"
	exit 0
fi

# --- medium: install or stop ---
stopAfter=$(cat "$dir/stop-after" 2> /dev/null)
if [ -n "$stopAfter" ]; then
	note "mode stop, $stopAfter s after passwd reaches the new disk, id: $(id)"
else
	note "mode install, id: $(id)"
fi
if [ ! -f "$dir/choices" ]; then
	fail "medium: no choices file"
	say "done $fails"
	exit 1
fi

# Wait for the Try R5 desktop. Enter on the welcome screen is Try R5 (it
# is chosen in advance), and Enter at Sign in signs in the medium's
# account without a password; Tracker runs only on the desktop.
sleep 30
i=0
while [ $i -lt 18 ] && ! running Tracker; do
	say "key ret"
	sleep 10
	i=$((i + 1))
done
if running Installer; then
	fail "medium: an Installer was already running before the test started it"
fi
running Tracker || note "medium: no Tracker after 180 s, starting anyway"
sleep 10
modes medium

R5_INSTALLER_TEST=$dir/choices /boot/system/apps/Installer \
	> /dev/null 2>&1 &
note "medium: Installer started"

# The shadow is written before anything else is copied. The whole install
# takes seconds, so the log is read five times a second.
i=0
while [ $i -lt 3000 ] && [ -z "$(logline 'Copy: shadow')" ]; do
	if [ -n "$(logline 'Install: refused\|Stopped in stage')" ]; then
		break
	fi
	sleep 0.2
	i=$((i + 1))
done
shadowLine=$(logline 'Copy: shadow')
target=$(logline 'Install: target mounted at ' \
	| sed 's/.*Install: target mounted at //')

if [ -n "$stopAfter" ]; then
	# The moment that matters: the medium's passwd is on the new disk, the
	# account step has not run. Stop then, before anything else is said.
	i=0
	while [ $i -lt 600 ] && [ -n "$target" ] \
			&& [ ! -e "$target/system/settings/etc/passwd" ]; do
		if [ -n "$(logline 'Account\|Install: done\|Stopped in stage')" ]; then
			break
		fi
		sleep 0.05
		i=$((i + 1))
	done
	[ "$stopAfter" != 0 ] && sleep "$stopAfter"
	# The case that matters is a cut after the locked shadow and the
	# medium's passwd have reached the disk: flush them, then stop.
	sync
	# Only the steps after the copy (the log's "Recovery: " and
	# "Account \"" lines), not the Erase lines that name "R5 Recovery".
	late=$(logline '[0-9] Recovery: \|[0-9] Account "\|Install: done')
	case "$shadowLine" in
		*"empty passwords locked: No error"*)
			pass "medium: shadow with empty passwords locked before the copy" ;;
		*)
			fail "medium: no \"Copy: shadow ... No error\" line" ;;
	esac
	if [ -z "$target" ] || [ ! -e "$target/system/settings/etc/passwd" ]; then
		fail "stop: passwd never reached the new disk (target \"$target\")"
	elif [ -n "$late" ]; then
		fail "stop: too late, the copy was over: $late"
	else
		pass "stop: during the copy, passwd on the new disk, no account step yet"
	fi
	# The host stops QEMU at once, like a power cut.
	say stop
	# Only if the host did not stop: what went wrong.
	sleep 5
	note "FAIL stop: the host did not stop QEMU"
	say "log $late"
	say "done 1"
	exit 1
fi

say "log $(logline 'test switch')"
say "log $shadowLine"
case "$shadowLine" in
	*"empty passwords locked: No error"*)
		pass "medium: shadow with empty passwords locked before the copy" ;;
	*)
		fail "medium: no \"Copy: shadow ... No error\" line"
		say "log $(tail -3 "$log" 2> /dev/null | tr '\n' '|')"
		say "shot failed"
		say "done $fails"
		exit 1 ;;
esac
if [ -e "$dir/choices" ]; then
	fail "medium: the Installer did not take the choices file"
fi
say "shot installing"

i=0
while [ $i -lt 2400 ] && [ -z "$(logline 'Install: done')" ]; do
	if [ -n "$(logline 'Install: refused\|Stopped in stage')" ]; then
		break
	fi
	sleep 1
	i=$((i + 1))
done
say "log $(logline 'Account \"')"
if [ -n "$(logline 'Install: done')" ]; then
	pass "medium: install done"
	say "shot done"
	say "installed $fails"
else
	fail "medium: no \"Install: done\" after 40 minutes"
	say "log $(tail -3 "$log" 2> /dev/null | tr '\n' '|')"
	say "shot failed"
	say "done $fails"
fi
