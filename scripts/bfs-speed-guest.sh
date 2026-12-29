#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# How long BFS takes for many small files and for one large file, to compare
# two images: the log also flushes the cache of the drive (#6052). In WSL,
# after the image build, once with each image:
#
#   TRTEST_ROOT=scripts/bfs-speed-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# The files are on the boot disk. That is an IDE disk in QEMU, which knows the
# flush command; the virtio driver does not, so a disk of that kind shows no
# difference. Nothing else may be busy on the computer.
#
# It runs as root before Sign in. Every result is one line
# "trtest: bfs-speed <round> <what> <milliseconds>" on the serial port, and the
# last one is "trtest: bfs-speed done". Look at the middle one of the rounds.

PATH=/boot/system/bin:/bin:$PATH
export PATH
folder=/boot/system/var/bfs-speed
rounds=5

say() { echo "trtest: bfs-speed $*" > /dev/dprintf 2> /dev/null; }
now() { echo $(($(date +%s%N) / 1000000)); }

# measure <what> <function>: with the writes that the system still had
measure() {
	start=$(now)
	"$2" || say "FAIL $1"
	sync
	say "$round $1 $(($(now) - start))"
}

small_files() {
	i=0
	while [ $i -lt 3000 ]; do
		echo "$text" > $folder/d$((i % 10))/file$i || return 1
		i=$((i + 1))
	done
}
remove_files() { rm -r $folder/d?; }
large_file() {
	dd if=/dev/zero of=$folder/large bs=1M count=256 2> /dev/null
}
# as an editor or a database does: each one has to be on the disk
saved_files() {
	i=0
	while [ $i -lt 200 ]; do
		echo "$text" > $folder/saved$i && sync $folder/saved$i || return 1
		i=$((i + 1))
	done
}

echo "trtest: start" > /dev/dprintf
sleep 30
	# (the start of the system itself is over)
text=$(dd if=/dev/urandom bs=1500 count=1 2> /dev/null | od -An -tx1)
round=1
while [ $round -le $rounds ]; do
	rm -rf $folder
	mkdir -p $folder
	for i in 0 1 2 3 4 5 6 7 8 9; do
		mkdir $folder/d$i
	done
	sync
	measure "3000 small files" small_files
	measure "remove them" remove_files
	measure "one file of 256 MB" large_file
	measure "200 files, each with fsync" saved_files
	round=$((round + 1))
done
rm -rf $folder
say "done"
echo "trtest: done" > /dev/dprintf 2> /dev/null
	# (ends qemu-tracker-cleanup.py)
