#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
#
# Guest side of scripts/qemu-reuse-fix-a.py. Started from UserBootscript
# after Sign in.
# Boot 1: checks Users removal, opens Settings at a fixed frame, captures
# Users & Accounts (empty & focused), enables Guest, opens Add account and
# creates Alex, captures Change password (other with BNote, and self),
# toggles Notifications and Virtual memory, then reboots.
# Boot 2: after Sign in captures (user, Alex password, Guest note), verifies
# persisted Notifications and Virtual memory files and pages.

say() { echo "reuse: $*" > /dev/dprintf 2> /dev/null; }
S=application/x-vnd.R5OS-Settings
phase=/boot/home/users/user/reuse-phase
log=/boot/home/users/user/reuse-log.txt
files=/boot/home/users/user/reuse-files.txt

n=0
while [ $n -lt 40 ]; do
	hey -s application/x-vnd.Be-TSKB get Frame of View 0 > /dev/null 2>&1 && break
	n=$((n + 1))
	sleep 2
done
say start

if [ ! -f "$phase" ]; then
	{
		echo "=== users-check ==="
		if [ -e /boot/system/preferences/Users ]; then
			echo "users-binary: PRESENT"
			say users-present
		else
			echo "users-binary: GONE"
			say users-gone
		fi
		echo "--- deskbar/tracker links matching Users ---"
		find /boot/system/data/deskbar /boot/home/users/user/config/settings/deskbar \
			/boot/home/users/user/config/settings/Tracker /boot/system/preferences \
			-iname "*user*" 2>/dev/null || true
		echo "--- virtual_memory before ---"
		ls -ld /boot/system/settings/kernel/drivers 2>&1 || true
		ls -la /boot/system/settings/kernel/drivers/virtual_memory 2>&1 || true
		cat /boot/system/settings/kernel/drivers/virtual_memory 2>&1 || true
	} > "$files"

	/system/preferences/Settings --page home > "$log" 2>&1 &
	sleep 12
	hey "$S" set Frame of Window 0 to "BRect(125,95,1155,705)" >> "$log" 2>&1
	sleep 2
	say shot home
	sleep 1

	# Users and Accounts
	/system/preferences/Settings --page accounts >> "$log" 2>&1
	sleep 8
	say shot accounts
	sleep 1

	# Focus the Email BTextField (empty with placeholder)
	say click 994 401
	sleep 2
	say shot accounts-email-focused
	sleep 1

	# Enable Guest so Sign in shows the Guest card and note on boot 2
	say click 368 488
	sleep 2

	# Open Add account (fName focused & empty, fUsername unfocused & empty)
	say click 402 413
	sleep 3
	say shot add-account
	sleep 1

	# Create account "Alex" (username auto-fills "alex") with a password
	say type Alex
	sleep 1
	say click 550 505
	sleep 1
	say type TestPass123!
	sleep 1
	say click 550 625
	sleep 1
	say type TestPass123!
	sleep 1
	say click 795 706
	sleep 5

	# Select Alex (row 1 in account list) and open Change password (shows BNote + BPasswordControl)
	say click 450 310
	sleep 2
	say click 928 468
	sleep 3
	say shot change-password-other
	sleep 1
	say key esc
	sleep 2

	# Select R5OS (row 0) and open Change password (shows BPasswordControl + strength bar)
	say click 450 255
	sleep 2
	say click 928 468
	sleep 3
	say shot change-password-self
	sleep 1
	say key esc
	sleep 2

	# Notifications: uncheck Enable notifications
	/system/preferences/Settings --page notifications >> "$log" 2>&1
	sleep 4
	say shot notifications-before
	sleep 1
	say click 370 212
	sleep 2
	say shot notifications
	sleep 1

	# Virtual memory: capture before (checks "The settings file could not be read")
	/system/preferences/Settings --page virtualmemory >> "$log" 2>&1
	sleep 4
	say shot virtualmemory-before
	sleep 1
	# Uncheck Automatic swap management
	say click 370 330
	sleep 2
	say shot virtualmemory
	sleep 1
	say key ret
	sleep 1

	{
		echo "=== after-write (boot 1) ==="
		echo "--- notifications ---"
		cat /boot/home/users/user/config/settings/system/notifications 2>&1 || true
		echo "--- virtual_memory ---"
		cat /boot/system/settings/kernel/drivers/virtual_memory 2>&1 || true
		echo "--- guest-enabled ---"
		cat /boot/system/settings/r5-guest-enabled 2>&1 || true
	} >> "$files"

	echo 1 > "$phase"
	sync
	say reboot
	shutdown -r
	sleep 30
	say reboot-failed
else
	{
		echo "=== after-restart (boot 2) ==="
		echo "--- notifications ---"
		cat /boot/home/users/user/config/settings/system/notifications 2>&1 || true
		echo "--- virtual_memory ---"
		cat /boot/system/settings/kernel/drivers/virtual_memory 2>&1 || true
	} >> "$files"

	/system/preferences/Settings --page notifications >> "$log" 2>&1 &
	sleep 14
	hey "$S" set Frame of Window 0 to "BRect(125,95,1155,705)" >> "$log" 2>&1
	sleep 2
	say shot notifications-after-restart
	sleep 1

	/system/preferences/Settings --page virtualmemory >> "$log" 2>&1
	sleep 6
	say shot virtualmemory-after-restart
	sleep 1
	say done
fi
