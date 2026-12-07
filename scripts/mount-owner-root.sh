#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Who owns a USB stick (#4946), the root side. scripts/qemu-mount-owner.py
# plants this as /boot/home/moroot and starts it from a system launch job.
# It asks the host to plug sticks in ("plug NAME"), to press keys, type and
# click (Sign in, the mount_server's "Mount read/write?" alert, the Deskbar
# menu and its log out alert), and checks who owns each stick. Every person
# signs in through Sign in, and switches user and logs out through the Deskbar
# menu on the screen. user and nicky do the file work in their own session
# (scripts/mount-owner-user.sh); Login wipes the guest home at sign in, so the
# guest's file work runs in a helper root starts as guest with su. Root only
# adds the second account and turns guest on, through Login
# (account_fixture), and reads.
say() { echo "mo: $*" > /dev/dprintf 2> /dev/null; }
owner() { stat -c %u "$1" 2> /dev/null; }
mounted() {
	[ -d "$1" ] && [ "$(stat -c %d "$1" 2> /dev/null)" != "$(stat -c %d / 2> /dev/null)" ]
}
fails=0
check() {
	if [ "$2" = "$3" ]; then say "PASS $1 ($2)"
	else say "FAIL $1 (got $2, want $3)"; fails=$((fails + 1)); fi
}
expect_ops() {
	# $1 label, $2 result of moops, $3 "ok" or "denied"
	case "$2" in
		*"create=0 rename=0 mkdir=0 rmdir=0 delete=0"*) got=ok ;;
		*) got=denied ;;
	esac
	check "$1:$(echo "$2" | tr '\n' ' ' | cut -c1-120)" "$got" "$3"
}
# Coordinates of the Sign in cards and buttons, from the host (mo-coords).
. /boot/home/mo-coords
shown() { cat /boot/system/settings/r5-desktop-session 2> /dev/null; }
wait_shown() {
	n=0
	while [ $n -lt 90 ] && [ "$(shown)" != "$1" ]; do sleep 1; n=$((n + 1)); done
	sleep 5
	check "Sign in shows $1" "$(shown)" "$1"
}
signed_in() { grep -qx "$1" /boot/system/settings/r5-desktop-sessions 2> /dev/null; }
# Plugs stick $1 in and presses "Mount read/write" (Tab to the first button,
# Space to press it) if the mount_server asks.
plug() {
	say "plug $1"
	# The alert is synchronous (BAlert::Go() in the mount_server's looper),
	# so scripting it would block: wait for it to be drawn instead.
	sleep 15
	say "shot alert-$1"
	sleep 2
	if ! mounted "/$1"; then
		say "key tab"
		sleep 1
		say "key spc"
	fi
	n=0
	while [ $n -lt 60 ] && ! mounted "/$1"; do
		sleep 1; n=$((n + 1))
	done
	if mounted "/$1"; then say "mounted /$1 ($(df "/$1" 2> /dev/null | tail -1 | tr -s ' ' | cut -c1-60))"
	else say "FAIL /$1 not mounted"; fails=$((fails + 1)); fi
	sleep 3
}
# Asks the session of $1 to do $2; prints the answer.
ask() {
	rm -f "/tmp/mo-res-$1"
	echo "$2" > "/tmp/mo-req-$1.tmp"
	chmod 644 "/tmp/mo-req-$1.tmp"
	mv "/tmp/mo-req-$1.tmp" "/tmp/mo-req-$1"
	n=0
	while [ $n -lt 60 ] && [ ! -s "/tmp/mo-res-$1" ]; do sleep 1; n=$((n + 1)); done
	cat "/tmp/mo-res-$1" 2> /dev/null
	rm -f "/tmp/mo-req-$1"
}
# Sign in as $1 (card at $2 $3) with password $4 ("" for none).
k=0
sign_in() {
	k=$((k + 1))
	sleep 8
	say "shot signin-$k-before-$1"
	say "click $2 $3"
	sleep 3
	say "shot signin-$k-$1"
	if [ -n "$4" ]; then say "type $4"; sleep 2; fi
	say "key ret"
	wait_shown "$1"
	say "shot desktop-$k-$1"
}

# Opens the Deskbar menu (the R5 pebble at the top of the Deskbar) with a
# click and clicks the item at $2 $3. The menu starts with About R5, Find,
# Show replicants handle, Show desktop, Mount, Settings, Deskbar preferences;
# then Lock screen (y 222), Switch user (248), Log out (274); for guest
# Shared folder (222) and Log out Guest (248).
m=0
deskbar_menu() {
	m=$((m + 1))
	say "click 1150 33"
	sleep 3
	say "shot menu-$m-$1"
	say "click $2 $3"
}

say start
cat > /tmp/moops << 'EOF'
r=""
echo hi > "$1/mo-file.txt"; r="$r create=$?"
mv "$1/mo-file.txt" "$1/mo-renamed.txt"; r="$r rename=$?"
mkdir "$1/mo-dir"; r="$r mkdir=$?"
rmdir "$1/mo-dir"; r="$r rmdir=$?"
rm "$1/mo-renamed.txt"; r="$r delete=$?"
echo "$r"
EOF
chmod 755 /tmp/moops
# Login keeps what is directly in /boot/home private: the other people run
# their copy from /tmp.
cp /boot/home/mouser /tmp/mouser
chmod 755 /tmp/mouser
n=0
while [ $n -lt 120 ] && ! hey -s application/x-vnd.Haiku-Login get Title of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 20

# 1. A FAT stick plugged in at the first start, nobody signed in: root's.
plug STICKA
check "STICKA at the first start belongs to root" "$(owner /STICKA)" 0

# 2. Try R5 signs the administrator in.
n=0
while [ $n -lt 40 ] && [ ! -s /tmp/mo-uid-user ]; do
	say "key ret"
	sleep 8; n=$((n + 1))
done
first=$(cat /tmp/mo-uid-user 2> /dev/null)
say "signed in: user uid $first"
sleep 5
check "STICKA goes to user at Sign in" "$(owner /STICKA)" "$first"
expect_ops "user on STICKA" "$(ask user "ops /STICKA")" ok

# 3. exFAT and another FAT stick plugged in while user is on screen.
plug STICKD
check "exFAT STICKD belongs to user" "$(owner /STICKD)" "$first"
expect_ops "user on exFAT STICKD" "$(ask user "ops /STICKD")" ok
plug STICKB
check "STICKB belongs to user" "$(owner /STICKB)" "$first"

# 4. A standard account and guest, through Login (as Users & Accounts does).
cp /boot/home/mofixture /tmp/mofixture
chmod 755 /tmp/mofixture
say "add nicky: $(/tmp/mofixture add nicky $NICKY_PASSWORD 2>&1)"
say "guest on: $(/tmp/mofixture guest on 2>&1)"
second=$(id -u nicky 2> /dev/null)
say "nicky uid $second gid $(id -g nicky 2> /dev/null), home $(ls -ld /boot/home/users/nicky 2> /dev/null)"
for who in nicky; do
	home=/boot/home/users/$who
	mkdir -p "$home/config/settings/boot"
	printf '#!/bin/sh\n/bin/sh /tmp/mouser > /tmp/mouser-%s.txt 2>&1 &\n' \
		"$who" > "$home/config/settings/boot/UserBootscript"
	chown -R "$who" "$home" 2> /dev/null
done

# 5. user switches to nicky through Sign in.
deskbar_menu user-switch 920 248
sign_in nicky $NICKY_X $NICKY_Y $NICKY_PASSWORD
if [ "$(shown)" != nicky ]; then
	# The rest needs nicky on screen: stop with the screen as it is.
	say "shot stopped"
	say "failures $fails"
	say done
	exit 1
fi
n=0
while [ $n -lt 30 ] && [ ! -s /tmp/mo-uid-nicky ]; do sleep 2; n=$((n + 1)); done
check "nicky's session runs as nicky" "$(cat /tmp/mo-uid-nicky 2> /dev/null)" "$second"
check "user is still signed in" "$(signed_in user && echo yes)" yes
check "after the switch STICKA stays with user" "$(owner /STICKA)" "$first"
check "after the switch STICKB stays with user" "$(owner /STICKB)" "$first"
check "after the switch STICKD stays with user" "$(owner /STICKD)" "$first"
expect_ops "nicky on user's STICKA" "$(ask nicky "ops /STICKA")" denied
plug STICKC
check "STICKC belongs to nicky" "$(owner /STICKC)" "$second"
expect_ops "nicky on STICKC" "$(ask nicky "ops /STICKC")" ok
expect_ops "user (hidden) on nicky's STICKC" "$(ask user "ops /STICKC")" denied

# 6. Back to user, who logs out. Nobody is on screen: nothing moves.
deskbar_menu nicky-switch 920 248
sign_in user $USER_X $USER_Y ""
deskbar_menu user-logout 920 274
sleep 6
say "shot logout-alert-user"
say "key ret"
n=0
while [ $n -lt 60 ] && signed_in user; do sleep 1; n=$((n + 1)); done
check "user is signed out" "$(signed_in user || echo out)" out
sleep 5
check "at Sign in STICKA stays with user" "$(owner /STICKA)" "$first"

# 7. nicky signs in again: user's sticks go to nicky.
sign_in nicky $NICKY_X $NICKY_Y $NICKY_PASSWORD
check "after user's log out STICKA goes to nicky" "$(owner /STICKA)" "$second"
check "after user's log out STICKB goes to nicky" "$(owner /STICKB)" "$second"
check "after user's log out exFAT STICKD goes to nicky" "$(owner /STICKD)" "$second"
check "STICKC stays with nicky" "$(owner /STICKC)" "$second"
expect_ops "nicky on STICKA" "$(ask nicky "ops /STICKA")" ok

# 8. Guest: a stick plugged in during a guest session is the guest's, and
#    goes to the next person after the guest logs out.
deskbar_menu nicky-switch 920 248
sign_in guest $GUEST_X $GUEST_Y ""
guestUid=$(id -u guest 2> /dev/null)
say "guest uid $guestUid"
plug STICKE
check "STICKE belongs to guest" "$(owner /STICKE)" "$guestUid"
# Login wipes the guest home at every guest sign in, so a UserBootscript
# planted earlier is gone: start the guest's helper as guest instead.
su guest -c "sh /tmp/mouser > /tmp/mouser-guest.txt 2>&1 &" 0<&- \
	> /tmp/mo-su-guest.txt 2>&1
say "su guest: $? $(head -c 200 /tmp/mo-su-guest.txt)"
n=0
while [ $n -lt 20 ] && [ ! -s /tmp/mo-uid-guest ]; do sleep 2; n=$((n + 1)); done
if [ -s /tmp/mo-uid-guest ]; then
	expect_ops "guest on STICKE" "$(ask guest "ops /STICKE")" ok
	expect_ops "guest on nicky's STICKC" "$(ask guest "ops /STICKC")" denied
else
	say "FAIL guest's session script did not start"; fails=$((fails + 1))
fi
deskbar_menu guest-logout 920 248
sleep 6
say "shot logout-alert-guest"
say "key ret"
n=0
while [ $n -lt 60 ] && signed_in guest; do sleep 1; n=$((n + 1)); done
check "guest is signed out" "$(signed_in guest || echo out)" out
sign_in nicky $NICKY_X $NICKY_Y $NICKY_PASSWORD
check "after the guest's log out STICKE goes to nicky" "$(owner /STICKE)" "$second"
expect_ops "nicky on STICKE" "$(ask nicky "ops /STICKE")" ok

# 9. The boot volume is unchanged.
check "boot volume owner and mode" "$(stat -c '%u %a' /boot)" "0 755"
grep "mount_server:" /var/log/syslog | while IFS= read -r line; do
	say "syslog $line"
done
say "shot end"
sleep 3
say "failures $fails"
sync
say done
