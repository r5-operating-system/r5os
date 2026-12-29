#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
#
# The administrator prompt in QEMU, the guest side. scripts/qemu-admin-prompt.py
# plants this as /boot/home/users/user/aptest and starts it from the UserBootscript, as
# the administrator (Try R5: no password). It says on the serial port what is
# on screen ("shot NAME") and which real key to press ("key NAME"); the host
# takes the screendump and presses the key with QEMU's own keyboard.

S=application/x-vnd.R5OS-Settings
out=/boot/home/users/user/aptest-out
mkdir -p "$out"
say() { echo "aptest: $*" > /dev/dprintf 2> /dev/null; }
shot() { sleep 3; say "shot $1"; sleep 3; }
note() { echo "$*" >> "$out/notes.txt"; }
grants() { note "grants: $(cat /boot/system/settings/r5-machine-unlock 2>&1 | tr '\n' ' ')"; }
# The lock button of Settings (1030 by 610 at its saved place on a 1280 by
# 800 screen), clicked with QEMU's tablet: a real click, as a person does it.
lock_press() {
	note "windows of $1: $(hey "$1" get Title of Window 0 2>&1 | tr '
' ' ')"
	say "click 363 677"
	sleep 2
}

say start
n=0
while [ $n -lt 30 ] && ! hey -s application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 10
note "start $(date)"
note "id: $(id)"
ls -ld /boot/system/settings/network /boot/system/settings/package-repositories \
	/boot/system/cache/package-repositories >> "$out/notes.txt" 2>&1
grants

# 1. pkgman in Terminal without sudo: refused, with "use sudo".
mkdir -p /tmp/pk/bin
printf '#!/bin/sh\necho demo\n' > /tmp/pk/bin/r5promptdemo
chmod 755 /tmp/pk/bin/r5promptdemo
cat > /tmp/pk/.PackageInfo << 'EOF'
name			r5promptdemo
version			1.0-1
architecture	any
summary			"Administrator prompt test"
description		"A package for the administrator prompt test."
packager		"R5 test <test@example.invalid>"
vendor			"R5 test"
licenses		{ "MIT" }
copyrights		{ "2026 R5OS Contributors" }
provides		{ r5promptdemo = 1.0-1 }
EOF
package create -C /tmp/pk /tmp/r5promptdemo-1.0-1-any.hpkg >> "$out/notes.txt" 2>&1
note "--- pkgman without sudo"
pkgman install -y /tmp/r5promptdemo-1.0-1-any.hpkg >> "$out/notes.txt" 2>&1
note "exit $?"
note "--- sudo pkgman (Try R5, empty password)"
echo "" | sudo -S pkgman install -y /tmp/r5promptdemo-1.0-1-any.hpkg >> "$out/notes.txt" 2>&1
note "exit $?"
note "installed: $(ls /boot/system/bin/r5promptdemo 2>&1)"
echo "" | sudo -S pkgman uninstall -y r5promptdemo >> "$out/notes.txt" 2>&1
note "uninstall exit $?"

# 2. Settings, Display: gray for the administrator too.
/boot/system/preferences/Settings --page display > /dev/null 2>&1 &
sleep 10
shot 01-settings-locked
grants

# 3. The lock: Sign in's screen, Yes with the real Enter key.
lock_press $S
shot 02-prompt-admin
# A program on the person's desktop tries to answer for the person.
hey application/x-vnd.Haiku-Login 'elys' to Window 0 >> "$out/notes.txt" 2>&1
hey application/x-vnd.Haiku-Login 'elan' >> "$out/notes.txt" 2>&1
shot 03-prompt-after-forge
say "key ret"
sleep 4
shot 04-settings-unlocked
grants

# 4. The Yes ends with the program.
hey -s $S quit > /dev/null 2>&1
sleep 5
grants
/boot/system/preferences/Settings --page display > /dev/null 2>&1 &
sleep 10
shot 05-settings-locked-again

# 5. No answer in two minutes is No.
lock_press $S
shot 06-prompt-again
sleep 125
shot 07-after-timeout
grants
hey -s $S quit > /dev/null 2>&1
sleep 3

# 6. A copy of Settings outside the packages: unknown publisher, No is the
# default, so Enter answers No.
cp /boot/system/preferences/Settings /boot/home/users/user/SettingsCopy
/boot/home/users/user/SettingsCopy --page display > /dev/null 2>&1 &
sleep 10
lock_press $S
shot 08-prompt-unknown
say "key ret"
sleep 4
shot 09-unknown-after-enter
grants
hey -s $S quit > /dev/null 2>&1
sleep 2

# 7. The person's desktop at 125 %, Sign in's at 100 %: the picture behind the
# prompt is still the whole desktop. DriveSetup asks when it starts. The host
# reads in the syslog whether there was a picture.
/boot/system/preferences/Settings --page display > /dev/null 2>&1 &
sleep 10
hey Settings dscl of View display of Window 0 with "scale=float(1.25)" \
	>> "$out/notes.txt" 2>&1
sleep 5
shot 10-scaled
/boot/system/apps/DriveSetup > /dev/null 2>&1 &
sleep 8
shot 11-prompt-scaled
say "key ret"
sleep 4
hey DriveSetup quit > /dev/null 2>&1
sleep 2
hey Settings dscl of View display of Window 0 with "scale=float(1.0)" \
	>> "$out/notes.txt" 2>&1
sleep 5
hey -s $S quit > /dev/null 2>&1
sleep 2

note "end $(date)"
say "done"
