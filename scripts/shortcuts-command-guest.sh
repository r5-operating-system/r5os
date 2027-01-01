#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for Haiku ticket 18545 (R5 #3175): the Shortcuts preferences
# call the fourth modifier column "Command", not "Alt". The guest side, run
# as the signed-in person from the UserBootscript:
#
#   TRTEST_GUEST=scripts/shortcuts-command-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# Column titles of a BColumnListView cannot be read with hey, so the check
# reads the program's own strings and takes a screendump of the window for
# a look. Every result is one line "trtest: 3175 PASS|FAIL|INFO <what>" on
# the serial port and in OUT/notes.txt.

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
quit_app() { hh "$1" quit > /dev/null 2>&1; sleep 2; }

SC=application/x-vnd.Haiku-Shortcuts
bin=/boot/system/preferences/Shortcuts

say start
n=0
while [ $n -lt 40 ] && ! hh application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"
shot sc-desktop                      # the host learns the screen size

if [ ! -f $bin ]; then
	fail 3175 "$bin is not in the image"
	say done
	exit 0
fi

# The program's strings, one per line: the old title was the string "Alt"
# on its own, the new one is "Command".
words=/tmp/trtest-shortcuts-strings
tr -c '[:print:]' '\n' < $bin > $words
alt=$(grep -c -x Alt $words)
cmd=$(grep -c -x Command $words)
note "3175 strings in Shortcuts: Alt $alt, Command $cmd"
rm -f $words
if [ "$alt" = 0 ] && [ "$cmd" != 0 ]; then
	pass 3175 "the modifier column title is Command, no Alt string left"
else
	fail 3175 "Shortcuts still has the string Alt ($alt) or no Command ($cmd)"
fi

# The window itself, for a look at the modifier column titles (English
# locale): Command, not Alt
quit_app $SC
$bin > /dev/null 2>&1 &
sleep 8
title=$(hh -o $SC get Title of Window 0 2> /dev/null | head -1)
info 3175 "Shortcuts window '$title'; look at 3175-shortcuts for the columns"
shot 3175-shortcuts
quit_app $SC
say done
