#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for Haiku ticket 20023 (R5 #3801): when the keymap switches
# Num Lock on ("LockSettings = NumLock"), input_server's modifiers have Num
# Lock at once, so Keymap shows its light on. The guest side, run as the
# signed-in person from the UserBootscript:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_GUEST=scripts/keymap-numlock-guest.sh \
#   TRTEST_EXTRA=BIN/ui_probe \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# The keymap is loaded with the keymap tool (as a start with that keymap
# does), and modifiers() is read with "ui_probe modifiers"
# (distro/tests/app_server/ui_probe.cpp), without pressing a key; hey gets
# no reply to input_server's 'Igmd' (round 12). Every result is one line
# "trtest: 3801 PASS|FAIL|INFO <what>" on the serial port and in
# OUT/notes.txt.

# Under the harness PATH is a shell variable but not exported.
PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
shot() { sleep 3; say "shot $1"; sleep 4; }
result() { say "$*"; note "$*"; }
pass() { result "$1 PASS $2"; }
fail() { result "$1 FAIL $2"; }
info() { result "$1 INFO $2"; }
hh() { timeout 5 /bin/hey "$@"; }

# Keymap is a launcher since #5674: its picture is on the Keyboard page.
KM=application/x-vnd.R5OS-Settings
NUM=32                                # B_NUM_LOCK, 0x20
P=/boot/home/users/user/ui_probe
chmod +x $P 2> /dev/null
# modifiers: modifiers() as a number, empty when not known
modifiers() {
	v=$(timeout 10 $P modifiers 2> /dev/null \
		| sed -n 's/^modifiers 0x\([0-9a-fA-F]*\)$/\1/p' | head -1)
	[ -n "$v" ] && echo $((0x$v))
}
numlock() { m=$(modifiers); [ -n "$m" ] && echo $((m & NUM)); }

say start
n=0
while [ $n -lt 40 ] && ! hh application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"
shot kn-desktop                      # the host learns the screen size

note "3801 modifiers at the start: '$(modifiers)'"
if [ -z "$(modifiers)" ]; then
	fail 3801 "ui_probe gives no modifiers: $(timeout 10 $P modifiers 2>&1 \
		| tr '\n' ' ' | cut -c1-200)"
	say done
	exit 0
fi

# The current keymap as source, and the same with Num Lock on at the start
old=/tmp/trtest-keymap.txt
new=/tmp/trtest-keymap-numlock.txt
keymap -d > $old 2> /dev/null
if ! grep -q '^LockSettings' $old; then
	fail 3801 "keymap -d gave no LockSettings line ($(wc -l < $old) lines)"
	say done
	exit 0
fi
note "3801 keymap lock settings before: $(grep '^LockSettings' $old)"
sed 's/^LockSettings.*/LockSettings = NumLock/' $old > $new

keymap -s $new >> "$out/notes.txt" 2>&1
sleep 3
on=$(numlock)
note "3801 modifiers after loading NumLock: '$(modifiers)'"
if [ "$on" = "$NUM" ]; then
	pass 3801 "input_server has Num Lock as soon as the keymap switches it on"
else
	fail 3801 "no Num Lock in input_server's modifiers after LockSettings = NumLock"
fi

/boot/system/preferences/Settings --page keyboard > /dev/null 2>&1 &
sleep 6
shot 3801-keymap-numlock-light
hh $KM quit > /dev/null 2>&1
sleep 2

# and back: the old keymap without Num Lock switches it off again
keymap -s $old >> "$out/notes.txt" 2>&1
sleep 3
note "3801 modifiers after the old keymap: '$(modifiers)'"
case "$(grep '^LockSettings' $old)" in
*NumLock*)
	info 3801 "the old keymap already had Num Lock on";;
*)
	if [ "$(numlock)" = 0 ]; then
		pass 3801 "loading the old keymap switches Num Lock off again"
	else
		fail 3801 "Num Lock stayed on after loading the old keymap"
	fi;;
esac
rm -f $old $new
say done
