#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check of #6576: windows that close during Stack and Tile. In WSL, after
# the image build:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_GUEST=scripts/stack-tile-close-guest.sh \
#   TRTEST_EXTRA=BIN/stack_tile_close_test \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# It runs as the signed-in person and takes about three minutes. Good: eight
# lines "trtest: 6576 PASS", no FAIL, and "trtest: done" as the last line.
# When the first line says that a window did not stack, the keys or the mouse
# did not work and the other results say nothing.

PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
T=/boot/home/users/user/stack_tile_close_test

say start
n=0
while [ $n -lt 40 ] && ! timeout 5 /bin/hey application/x-vnd.Be-TSKB \
		get Frame of Window 0 > /dev/null 2>&1; do
	sleep 2
	n=$((n + 1))
done
sleep 15
say "shot mk-desktop"
sleep 4
if ! chmod +x $T; then
	say "6576 FAIL no program $T"
	say done
	exit 0
fi
# It says "done" itself, also when app_server does not answer.
$T
code=$?
if [ $code != 0 ]; then
	say "6576 FAIL the program ended with $code"
	say done
fi
