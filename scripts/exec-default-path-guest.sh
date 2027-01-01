#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #5575: a program started without PATH in the environment
# finds other programs, so "timeout 5 head -c 512 FILE" works in a job of the
# launch daemon too. Run in WSL, after the image build:
#
#   TRTEST_GUEST=scripts/exec-default-path-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# Before the fix every line "without PATH" fails with exit code 127, which
# shows the cause; the lines "with PATH" passed then, too.
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
file=$out/5575.txt
/bin/dd if=/dev/zero of="$file" bs=1024 count=4 2> /dev/null
say() {
	echo "trtest: $*" > /dev/dprintf 2> /dev/null
	echo "$*" >> "$out/notes.txt"
}
# check NAME WANTED COMMAND...: the command prints WANTED bytes and ends well
check() {
	name=$1; wanted=$2; shift 2
	"$@" > "$out/output" 2> "$out/errors"
	code=$?
	got=$(/bin/wc -c < "$out/output" | /bin/tr -d ' ')
	if [ $code -eq 0 ] && [ "$got" = "$wanted" ]; then
		say "5575 PASS $name"
	else
		say "5575 FAIL $name: exit $code, $got bytes," \
			"$(/bin/head -1 "$out/errors")"
	fi
}
say start
P=PATH=/bin
check "head with PATH" 512 \
	/bin/env -i $P /bin/timeout 5 head -c 512 "$file"
check "cat with PATH" 4096 /bin/env -i $P /bin/timeout 5 cat "$file"
check "head without PATH" 512 /bin/env -i /bin/timeout 5 head -c 512 "$file"
check "cat without PATH" 4096 /bin/env -i /bin/timeout 5 cat "$file"
check "a shell without PATH" 512 \
	/bin/env -i /bin/sh -c "timeout 5 head -c 512 '$file'"
/bin/env -i /bin/timeout 1 sleep 5
code=$?
[ $code -eq 124 ] && say "5575 PASS the time limit" \
	|| say "5575 FAIL the time limit: exit $code"
/bin/env -i /bin/timeout 5 r5-no-such-program 2> /dev/null
code=$?
[ $code -eq 127 ] && say "5575 PASS a program that does not exist" \
	|| say "5575 FAIL a program that does not exist: exit $code"
sync; sleep 5
say done
