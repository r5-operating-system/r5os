#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check of the FAT driver after #6578: files that are made, moved, renamed
# and removed keep their contents, also after the volume was mounted again.
# This is the ordinary use of what changed. It does not make the memory run
# out: nothing in R5 can do that for one driver.
#
#   TRTEST_ROOT=scripts/fat-move-root.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# It runs as root before Sign in and takes about a minute. Every result is one
# line "trtest: 6578 PASS|FAIL <what>" on the serial port; the last line is
# "trtest: done".

PATH=/boot/system/bin:/bin:$PATH
export PATH
image=/boot/home/fatmove.img
dir=/fatmove6578
count=200
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
check() {
	# check WHAT COMMAND...
	what=$1
	shift
	if "$@" > /dev/null 2>&1; then say "6578 PASS $what"
	else say "6578 FAIL $what"; fi
}

# File N has the line "file N". Those with a number that can be divided by 4
# are removed, the others are in "to" as moved-N.
contents_ok() {
	n=0
	while [ $n -lt $count ]; do
		if [ $((n % 4)) -eq 0 ]; then
			[ ! -e "$dir/from/a long name $n" ] || return 1
			[ ! -e "$dir/to/moved-$n" ] || return 1
		else
			[ "$(cat "$dir/to/moved-$n")" = "file $n" ] || return 1
		fi
		n=$((n + 1))
	done
	# nothing is left in the first folder, and nothing double in the second
	[ "$(ls "$dir/from" | wc -l)" -eq 0 ] || return 1
	[ "$(ls "$dir/to" | wc -l)" -eq $((count - count / 4)) ]
}

make_files() {
	n=0
	while [ $n -lt $count ]; do
		# empty first: its number then comes from its place in the folder
		: > "$dir/from/a long name $n" || return 1
		n=$((n + 1))
	done
	n=0
	while [ $n -lt $count ]; do
		echo "file $n" > "$dir/from/a long name $n" || return 1
		n=$((n + 1))
	done
}

move_files() {
	n=0
	while [ $n -lt $count ]; do
		if [ $((n % 4)) -eq 0 ]; then
			rm "$dir/from/a long name $n" || return 1
		else
			mv "$dir/from/a long name $n" "$dir/to/moved-$n" || return 1
		fi
		n=$((n + 1))
	done
}

# a file that is removed while it is open keeps its contents until it is closed
removed_while_open() {
	echo "still here" > "$dir/open" || return 1
	exec 5< "$dir/open"
	rm "$dir/open" && echo "another" > "$dir/open"
	read -r line <&5
	exec 5<&-
	[ "$line" = "still here" ] && [ "$(cat "$dir/open")" = "another" ]
}

mkdir -p $dir
dd if=/dev/zero of=$image bs=1024 count=32768 2> /dev/null
dev=$(diskimage register $image 2>&1 \
	| sed -n 's/.*\(\/dev\/[^ "]*\).*/\1/p' | head -1)
if [ -n "$dev" ] && mkfs -t fat -q "$dev" FATMOVE > /dev/null 2>&1 \
	&& mount -t fat "$dev" $dir; then
	mkdir $dir/from $dir/to
	check "$count files are made" make_files
	check "they are moved, renamed and removed" move_files
	check "their contents" contents_ok
	check "a file that is removed while it is open" removed_while_open
	check "the volume is unmounted" unmount $dir
	check "and mounted again" mount -t fat "$dev" $dir
	check "their contents after that" contents_ok
	unmount $dir
else
	say "6578 FAIL no FAT volume could be made and mounted"
fi
[ -n "$dev" ] && diskimage unregister "$dev" > /dev/null 2>&1
rm -f $image
sync
say "done"
