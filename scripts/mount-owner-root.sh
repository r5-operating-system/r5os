#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Who owns a USB stick (#4946), the root side. scripts/qemu-mount-owner.py
# plants this as /boot/home/moroot and starts it from a system launch job.
# It asks the host to plug FAT sticks in ("plug NAME"), answers the
# mount_server's "Mount read/write?" alert with real keys, and checks who owns
# each stick. The person signed in at the screen does the file work in their
# own session (scripts/mount-owner-user.sh). A second account's turn is the
# session files Login writes on a switch and a log out, written here the same
# way, and its file work runs with su.
say() { echo "mo: $*" > /dev/dprintf 2> /dev/null; }
owner() { stat -c %u "$1" 2> /dev/null; }
mounted() {
	[ -d "$1" ] && [ "$(stat -c %d "$1" 2> /dev/null)" != "$(stat -c %d / 2> /dev/null)" ]
}
check() {
	if [ "$2" = "$3" ]; then say "PASS $1 ($2)"; else say "FAIL $1 (got $2, want $3)"; fi
}
# Plugs stick $1 in and presses "Mount read/write" (Tab to the first button,
# Space to press it).
plug() {
	say "plug $1"
	# The alert is synchronous (BAlert::Go() in the mount_server's looper), so
	# scripting it would block: wait for it to be drawn instead.
	sleep 15
	say "shot alert-$1"
	sleep 2
	say "key tab"
	sleep 1
	say "key spc"
	n=0
	while [ $n -lt 60 ] && ! mounted "/$1"; do
		sleep 1; n=$((n + 1))
	done
	if mounted "/$1"; then say "mounted /$1"; else say "FAIL /$1 not mounted"; fi
	sleep 2
}
# Asks the signed-in session to do the file work on $1.
session_ops() {
	rm -f /tmp/mo-res
	echo "$1" > /tmp/mo-req
	chmod 644 /tmp/mo-req
	n=0
	while [ $n -lt 60 ] && [ ! -s /tmp/mo-res ]; do sleep 1; n=$((n + 1)); done
	cat /tmp/mo-res 2> /dev/null
	rm -f /tmp/mo-req
}
write_session() {
	printf '%s\n' "$1" > /boot/system/settings/r5-desktop-session
	chmod 600 /boot/system/settings/r5-desktop-session
}
write_sessions() {
	printf "$1" > /boot/system/settings/r5-desktop-sessions.tmp
	chmod 600 /boot/system/settings/r5-desktop-sessions.tmp
	mv /boot/system/settings/r5-desktop-sessions.tmp \
		/boot/system/settings/r5-desktop-sessions
}

say start
printf 'r=""
echo hi > "$1/mo-file.txt"; r="$r create=$?"
mv "$1/mo-file.txt" "$1/mo-renamed.txt"; r="$r rename=$?"
mkdir "$1/mo-dir"; r="$r mkdir=$?"
rmdir "$1/mo-dir"; r="$r rmdir=$?"
rm "$1/mo-renamed.txt"; r="$r delete=$?"
echo "$r"
' > /tmp/moops
printf 'echo x > "$1/nicky.txt"; echo " create=$?"
' > /tmp/motry
chmod 755 /tmp/moops /tmp/motry
n=0
while [ $n -lt 120 ] && ! hey -s application/x-vnd.Haiku-Login get Title of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 20

# 1. A stick plugged in at Sign in, while nobody is signed in: root's.
plug STICKA
check "STICKA at Sign in belongs to root" "$(owner /STICKA)" 0

# 2. Sign in (the administrator, Try R5: no password).
n=0
while [ $n -lt 40 ] && [ ! -s /tmp/mo-uid ]; do
	say "key ret"
	sleep 8; n=$((n + 1))
done
first=$(cat /tmp/mo-uid 2> /dev/null)
firstName=$(cat /tmp/mo-name 2> /dev/null)
say "signed in: $firstName uid $first"
sleep 5
check "STICKA goes to the person who signs in" "$(owner /STICKA)" "$first"
say "session ops STICKA:$(session_ops /STICKA)"

# 3. A stick plugged in while that person is on screen.
plug STICKB
check "STICKB belongs to the person on screen" "$(owner /STICKB)" "$first"
say "session ops STICKB:$(session_ops /STICKB)"

# 4. A second account, and a switch to it (Login's session files).
useradd -d /boot/home/users/nicky nicky > /dev/null 2>&1
mkdir -p /boot/home/users/nicky
chown nicky /boot/home/users/nicky
second=$(id -u nicky 2> /dev/null)
secondGid=$(id -g nicky 2> /dev/null)
say "second account nicky uid $second gid $secondGid"
write_session nicky
write_sessions "$firstName\nnicky\n"
sleep 3
check "after the switch STICKA stays with $firstName" "$(owner /STICKA)" "$first"
check "after the switch STICKB stays with $firstName" "$(owner /STICKB)" "$first"
say "nicky on STICKA (not theirs):$(su -c "sh /tmp/motry /STICKA" nicky 2>&1 0<&- | tail -1)"

plug STICKC
check "STICKC belongs to nicky" "$(owner /STICKC)" "$second"
say "nicky ops STICKC:$(su -c "sh /tmp/moops /STICKC" nicky 2>&1 0<&-)"
say "$firstName ops STICKC (not theirs):$(session_ops /STICKC)"

# 5. The first person logs out while nicky is shown: their sticks go to nicky.
write_sessions "nicky\n"
write_session nicky
sleep 3
check "after the log out STICKA goes to nicky" "$(owner /STICKA)" "$second"
check "after the log out STICKB goes to nicky" "$(owner /STICKB)" "$second"
check "STICKC stays with nicky" "$(owner /STICKC)" "$second"
check "STICKA group is nicky's" "$(stat -c %g /STICKA)" "$secondGid"
say "nicky ops STICKA:$(su -c "sh /tmp/moops /STICKA" nicky 2>&1 0<&-)"

# 6. The boot volume is unchanged.
say "boot volume: $(stat -c '%u %a' /boot)"
grep "mount_server:" /var/log/syslog | while IFS= read -r line; do
	say "syslog $line"
done
say "shot end"
sleep 3
sync
say done
