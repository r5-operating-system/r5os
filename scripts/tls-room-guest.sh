#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #6615 (gcc and other programs crash, because there is no
# room for thread-local data behind the stack). Run in WSL, after the image
# build:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_GUEST=scripts/tls-room-guest.sh \
#   TRTEST_EXTRA=BIN/tls_room_test:BIN/libtlsroom_small.so:BIN/libtlsroom_big.so:BIN/libtlsroom_ie.so:BIN/libtlsroom_iebig.so:BIN/libtlsroom_base.so:BIN/libtlsroom_user.so:BIN/tls_leak_test:BIN/libtlsleak_a.so:BIN/libtlsleak_b.so:BIN/libtlsleak_big.so \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# Every program runs without and with DISABLE_ASLR=1. If gcc is installed in
# the image it compiles, links and runs a small program too; if not, there is
# a line "INFO no gcc". Each program ends with "exit 0", and the last line is
# "trtest: done".
#
# With an image from before the fix, gcc should crash with DISABLE_ASLR=1, and
# tls_room_test stops at "FAIL load: ie": that loader refuses every library
# with initial-exec data.
PATH=/boot/system/bin:/bin:$PATH
export PATH
home=/boot/home/users/user
out=$home/trtest-out
work=$home/tls-room
mkdir -p "$out" "$work"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }

# name, command...: with and without DISABLE_ASLR
run() {
	name=$1
	shift
	for aslr in on off; do
		if [ $aslr = off ]; then
			DISABLE_ASLR=1 "$@" > "$out/notes.txt" 2>&1
		else
			env -u DISABLE_ASLR "$@" > "$out/notes.txt" 2>&1
		fi
		code=$?
		while read -r line; do
			say "6615 $name, ASLR $aslr: $line"
		done < "$out/notes.txt"
		if [ $code -eq 0 ]; then
			say "6615 PASS $name, ASLR $aslr: exit 0"
		else
			say "6615 FAIL $name, ASLR $aslr: exit $code"
		fi
	done
}

say start
chmod +x "$home/tls_room_test" "$home/tls_leak_test"
run tls_room_test "$home/tls_room_test" "$home" 200
run tls_leak_test "$home/tls_leak_test" 1000 200

if command -v gcc > /dev/null 2>&1; then
	cat > "$work/small.c" <<'END'
#include <stdio.h>
static __thread int value = 3;
int main(void) { printf("small program %d\n", ++value); return value != 4; }
END
	cat > "$work/large.cpp" <<'END'
#include <algorithm>
#include <iostream>
#include <map>
#include <string>
#include <vector>
int main()
{
	std::map<std::string, std::vector<int>> all;
	all["one"] = { 3, 1, 2 };
	std::sort(all["one"].begin(), all["one"].end());
	std::cout << "large program " << all["one"][2] << std::endl;
	return all["one"][0] != 1;
}
END
	run "gcc -c" gcc -O2 -c -o "$work/small.o" "$work/small.c"
	run "gcc" gcc -O2 -o "$work/small" "$work/small.c"
	run "the small program" "$work/small"
	run "g++" g++ -O2 -o "$work/large" "$work/large.cpp"
	run "the large program" "$work/large"
else
	say "6615 INFO no gcc in this image"
fi
sync
say done
