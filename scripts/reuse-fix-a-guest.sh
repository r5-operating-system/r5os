#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
#
# Guest side of scripts/qemu-reuse-fix-a.py. Started from UserBootscript
# after Sign in. The first boot opens Settings, writes Notifications and
# Virtual memory, and reboots. The second boot reads those files back.

say() { echo "reuse: $*" > /dev/dprintf 2> /dev/null; }
S=application/x-vnd.R5OS-Settings
phase=/boot/home/reuse-phase
log=/boot/home/reuse-log.txt

n=0
while [ $n -lt 40 ]; do
	hey -s application/x-vnd.Be-TSKB get Frame of View 0 > /dev/null 2>&1 && break
	n=$((n + 1))
	sleep 2
done
say start

if [ ! -f "$phase" ]; then
	if [ -f /boot/system/preferences/Users ]; then
		say users-present
	else
		say users-gone
	fi
	/system/preferences/Settings --page home > "$log" 2>&1 &
	sleep 8
	say shot home
	sleep 1
	/system/preferences/Settings --page display >> "$log" 2>&1
	sleep 5
	say shot display
	sleep 1
	/system/preferences/Settings --page accounts >> "$log" 2>&1
	sleep 5
	say shot accounts
	hey -s "$S" do Invoke of Button add of Window 0 >> "$log" 2>&1
	sleep 3
	say shot add-account
	say key esc
	sleep 1
	hey -s "$S" do Invoke of Button password of Window 0 >> "$log" 2>&1
	sleep 3
	say shot change-password
	say key esc
	sleep 1
	/system/preferences/Settings --page notifications >> "$log" 2>&1
	sleep 4
	hey -s "$S" set Value of CheckBox server to 0 >> "$log" 2>&1
	sleep 2
	say shot notifications
	/system/preferences/Settings --page virtualmemory >> "$log" 2>&1
	sleep 4
	hey -s "$S" set Value of CheckBox automatic to 0 >> "$log" 2>&1
	sleep 2
	say shot virtualmemory
	echo 1 > "$phase"
	sync
	say reboot
	shutdown -r
	sleep 30
	say reboot-failed
else
	{
		echo '--- notifications ---'
		cat /boot/home/config/settings/system/notifications
		echo '--- virtual memory ---'
		cat /boot/system/settings/kernel/drivers/virtual_memory
	} > /boot/home/reuse-files.txt 2>&1
	say shot after-restart
	say done
fi
