#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for Haiku ticket 19127 (R5 #3402): a held Caps Lock or Num
# Lock switches once, not on and off with every repeat. The guest side, run
# as the signed-in person from the UserBootscript:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_GUEST=scripts/lock-key-repeat-guest.sh \
#   TRTEST_EXTRA=BIN/ui_probe \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# A repeat is a second key down without a key up in between: the host
# sends "hold QCODE down" twice and then "hold QCODE up" with QEMU's
# keyboard. First the same with "a" in StyledEdit shows that a second key
# down arrives as a repeat ("aa", 2 bytes). Then Caps Lock and Num Lock are held the
# same way and modifiers() is read with "ui_probe modifiers"
# (distro/tests/app_server/ui_probe.cpp; hey got no reply to 'Igmd').
# Every result is one line "trtest: 3402 PASS|FAIL|INFO <what>" on the
# serial port and in OUT/notes.txt.

# Under the harness PATH is a shell variable but not exported.
PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
out=/boot/home/users/user/trtest-out
h=/boot/home/users/user
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
shot() { sleep 3; say "shot $1"; sleep 4; }
result() { say "$*"; note "$*"; }
pass() { result "$1 PASS $2"; }
fail() { result "$1 FAIL $2"; }
info() { result "$1 INFO $2"; }
hh() { timeout 5 /bin/hey "$@"; }
windows() {
	n=$(hh -o "$1" count Window 2> /dev/null | head -1)
	case "$n" in ''|*[!0-9]*) echo 0;; *) echo "$n";; esac
}
win_of() {
	c=$(windows "$1"); i=0
	while [ "$i" -lt "$c" ]; do
		hh -s "$1" get Frame of View "$2" of Window $i > /dev/null 2>&1 \
			&& { echo $i; return 0; }
		i=$((i + 1))
	done
	return 1
}

SE=application/x-vnd.Haiku-StyledEdit
P=$h/ui_probe
chmod +x $P 2> /dev/null
modifiers() {
	v=$(timeout 10 $P modifiers 2> /dev/null \
		| sed -n 's/^modifiers 0x\([0-9a-fA-F]*\)$/\1/p' | head -1)
	[ -n "$v" ] && echo $((0x$v))
}
# lock BIT: 1 when that lock is on, 0 when off, empty when not known
lock() { m=$(modifiers); [ -n "$m" ] && { [ $((m & $1)) != 0 ] && echo 1 || echo 0; }; }
# repeat QCODE: two key downs, then the key up
repeat() {
	say "hold $1 down"; sleep 0.3
	say "hold $1 down"; sleep 0.3
	say "hold $1 up"; sleep 2
}

say start
n=0
while [ $n -lt 40 ] && ! hh application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"
shot lr-desktop                      # the host learns the screen size

# Does a second key down arrive as a repeat? "a" in an empty StyledEdit
: > $h/repeat.txt
/boot/system/apps/StyledEdit $h/repeat.txt > /dev/null 2>&1 &
sleep 6
sw=$(win_of $SE textview) || sw=0
hh $SE set Active of Window $sw to true > /dev/null 2>&1
sleep 1
repeat a
# the length of the text, as scripts/haiku-fixes-input-guest.sh reads it
typed=$(hh -o $SE count Text of View textview of Window $sw 2> /dev/null | head -1)
note "3402 StyledEdit after a, a, up: '$typed' bytes"
shot 3402-repeat-a
# Only when the repeat arrives can a lock that ends as it started be a
# failure; otherwise the results below are INFO.
proven=no
case "$typed" in
2)	proven=yes
	info 3402 "a second key down arrives as a repeat (StyledEdit has 2 bytes)";;
*)	info 3402 "StyledEdit has '$typed' bytes, not 2: the repeat may not arrive";;
esac

for k in caps_lock:8:Caps num_lock:32:Num; do
	code=${k%%:*}; rest=${k#*:}; bit=${rest%%:*}; name=${rest#*:}
	before=$(lock $bit)
	repeat $code
	after=$(lock $bit)
	note "3402 $name Lock before '$before', after a held press '$after'"
	if [ -z "$before" ] || [ -z "$after" ]; then
		fail 3402 "no modifiers from ui_probe for $name Lock"
	elif [ "$after" != "$before" ]; then
		pass 3402 "a held $name Lock switches once ($before -> $after)"
	elif [ $proven = no ]; then
		info 3402 "a held $name Lock ends as it started ($before), repeat not proven"
	else
		fail 3402 "a held $name Lock ends as it started ($before): it switched twice"
	fi
	# back as it was, with one plain press
	[ "$after" != "$before" ] && { say "key $code"; sleep 2; }
done
say done
