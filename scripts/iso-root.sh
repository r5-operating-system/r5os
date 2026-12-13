#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The root side of scripts/iso-guest.sh, from a system launch job
# (TRTEST_ROOT of scripts/qemu-tracker-cleanup.py). It tries an opened disk
# image as someone else: uid and gid 2001, which no person on the image has,
# through "iso-test-tool as". The guest asks by writing /tmp/iso-req (the
# mount point); the answer is /tmp/iso-res.
# Then the guest logs "user" out and writes /tmp/iso-logout ("PR MOUNTPOINT")
# and /tmp/iso-failed (1 when one of its checks failed). Its script ends with
# the session, so this one checks that the image went and says the result.
cp /boot/home/users/user/iso-test-tool /tmp/iso-test-tool
chmod 755 /tmp/iso-test-tool
notes=/boot/home/users/user/trtest-out/notes.txt
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> $notes; }
failed=0
check() {
	if [ "$2" = "$3" ]; then
		note "ok   $1: $2"
	else
		note "FAIL $1: got '$2', want '$3'"
		failed=1
	fi
}
mounted() { df 2> /dev/null | grep -c R5ISOTEST; }
images() { diskimage list 2> /dev/null | grep -c iso-test.iso; }
signed_in() {
	cat /boot/system/settings/r5-desktop-sessions 2> /dev/null | grep -cx user
}

after_logout() {
	set -- $(cat /tmp/iso-logout)
	pr=$1
	mp=$2
	rm -f /tmp/iso-logout
	k=0
	while [ $k -lt 90 ] && [ "$(signed_in)" != 0 ]; do
		sleep 1; k=$((k + 1))
	done
	check "user logged out (after ${k} s)" "$(signed_in)" 0
	k=0
	while [ $k -lt 30 ] && [ "$(mounted)" != 0 ]; do sleep 1; k=$((k + 1)); done
	sleep 3
	say "shot iso-logged-out"
	sleep 6
	check "unmounted at log out" "$(mounted)" 0
	check "unregistered at log out" "$(images)" 0
	check "mount point gone at log out" \
		"$(test -e "$mp" && echo there || echo gone)" gone
	note "syslog: $(grep -a 'disk image' /var/log/syslog 2> /dev/null \
		| tail -4 | tr '\n' ';')"
	note "end $(date)"
	guest=$(cat /tmp/iso-failed 2> /dev/null)
	if [ "$failed" = 0 ] && [ "$guest" = 0 ]; then
		say "$pr PASS"
	else
		say "$pr FAIL"
	fi
	say done
}

n=0
while [ $n -lt 2400 ]; do
	if [ -f /tmp/iso-logout ]; then
		after_logout
		exit 0
	fi
	if [ -f /tmp/iso-req ]; then
		mp=$(cat /tmp/iso-req)
		rm -f /tmp/iso-req
		/tmp/iso-test-tool as 2001 2001 "$mp" "$mp/readme.txt" \
			> /tmp/iso-res.tmp 2>&1
		chmod 644 /tmp/iso-res.tmp
		mv /tmp/iso-res.tmp /tmp/iso-res
	fi
	sleep 1
	n=$((n + 1))
done
