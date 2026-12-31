#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check of #6574 (fork() and memory areas), #6575 (threads that exit while
# a CPU-time timer runs) and #6579 (a forced unmount of a volume in use). In
# WSL, after the image build, with BFS_SHELL the bfs_shell of the build:
#
#   scripts/build-stability-tests.sh BIN
#   truncate -s 200M forced.img
#   BFS_SHELL --initialize forced.img forced "block_size 2048"
#   TRTEST_ROOT=scripts/kernel-fork-timer-unmount-root.sh \
#   TRTEST_DISKS=forced.img \
#   TRTEST_EXTRA=BIN/fork_area_test:BIN/cpu_timer_thread_exit_test:BIN/forced_unmount_test \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# It runs as root before Sign in and takes about two minutes. Every result is
# one line "trtest: <issue> PASS|FAIL|INFO <what>" on the serial port. Each of
# the three ends with "exit 0", and the last line is "trtest: done".
#
# A kernel from before the fixes should give:
#   6579  FAIL "the unmount can be killed", for the mapped file
#   6575  a kernel panic, but not in every run
#   6574  FAIL "fork() copies the area after that" (three times), FAIL "the
#         area has the rights that it had before", and then a kernel panic with
#         the locked area
# After a panic there is no "trtest: done".

PATH=/boot/system/bin:/bin:$PATH
export PATH
home=/boot/home/users/user
volume=/forced6579
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }

# issue, program, arguments
run() {
	issue=$1
	name=$2
	shift 2
	cp "$home/$name" "/tmp/$name" && chmod +x "/tmp/$name" \
		|| { say "$issue FAIL no program $name"; return; }
	say "$issue INFO $name starts"
	# Line by line: a panic must not take the earlier results with it.
	{ "/tmp/$name" "$@" 2>&1; echo "exit $?"; } | while read -r line; do
		say "$issue $line"
	done
}

mkdir -p $volume
found=
for raw in $(find /dev/disk/virtual -name raw 2> /dev/null); do
	# The system is a BFS volume too: only the one named "forced" is ours.
	mount -t bfs "$raw" $volume > /dev/null 2>&1 || continue
	if df $volume | grep -qw forced; then
		found=1
		break
	fi
	unmount $volume > /dev/null 2>&1
done
if [ -n "$found" ]; then
	run 6579 forced_unmount_test $volume
else
	say "6579 FAIL no BFS disk named forced could be mounted"
fi

run 6575 cpu_timer_thread_exit_test
run 6574 fork_area_test
sync
say "done"
