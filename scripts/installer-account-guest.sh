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
#            a number of seconds after the shadow was written, while the
#            copy still runs; the host then stops QEMU at once, like a
#            power cut.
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
# Once per start: a second launch of this job (seen in the stop run of
# 13 Dec, during the copy) only says so and leaves; it must not end the
# run with its own "done". Each image copy starts once, and the install
# leaves system/cache/tmp (/tmp) empty on the new disk.
if ! mkdir /tmp/trtest-installer.lock 2> /dev/null; then
	note "second start of the guest ignored (pid $$, parent $PPID)"
	exit 0
fi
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
	note "mode stop, $stopAfter seconds after the shadow, id: $(id)"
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
sleep 20
if [ -e "$dir/choices" ]; then
	fail "medium: the Installer did not take the choices file"
fi
say "shot installing"
say "log $(logline 'test switch')"

# The shadow is written before anything else is copied.
i=0
while [ $i -lt 600 ] && [ -z "$(logline 'Copy: shadow')" ]; do
	if [ -n "$(logline 'Install: refused\|Stopped in stage')" ]; then
		break
	fi
	sleep 1
	i=$((i + 1))
done
shadowLine=$(logline 'Copy: shadow')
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

if [ -n "$stopAfter" ]; then
	sleep "$stopAfter"
	# Still in the copy: no account step and no end yet.
	if [ -n "$(logline 'Account\|Install: done')" ]; then
		fail "stop: the copy was already over after $stopAfter s"
	fi
	say "log $(tail -1 "$log" 2> /dev/null)"
	say "shot before-stop"
	# No sync: the host stops QEMU at once, like a power cut.
	say stop
	sleep 600
	exit 0
fi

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
