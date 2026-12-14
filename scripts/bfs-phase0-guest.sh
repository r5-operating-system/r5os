#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Guest half of scripts/bfs-phase0-test.py. The mode file next to this
# script says what to do:
#   fill    fill the BFS disk (files, attributes, indices, deletes), checkfs,
#           remount and compare, then rename it while mounted (must fail) and
#           unmounted (must work)
#   broken  disk A has a stale and a missing index entry and an attribute
#           that runs past its inode: checkfs must find them and repair them;
#           disk B has a directory whose leaves loop and a broken duplicate
#           array: reading them must end with an error, not hang or crash
# Lines go to the serial port as "bfs0: ...".

HERE=/boot/home/users/user
say() { echo "bfs0: $*" > /dev/dprintf 2> /dev/null; }
step() { if [ "$2" -eq 0 ]; then say "$1 ok"; else say "$1 fail $2"; fi; }
# Every line of a file, one serial line each, with a prefix.
lines() { while IFS= read -r line; do say "$1 $line"; done < "$2"; }

MODE=$(cat $HERE/bfs0-mode 2> /dev/null)
say "start $MODE"
sleep 20

A=/dev/disk/ata/0/slave/raw
B=/dev/disk/ata/1/master/raw
MA=$HERE/bfs0-a
MB=$HERE/bfs0-b
mkdir -p $MA $MB

# What the volume holds, in a stable order: every path with type and size,
# the test attributes (hashed), and some queries.
manifest() {
	(
		cd "$1" || exit 1
		find . | LC_ALL=C sort | while IFS= read -r f; do
			echo "$f $(stat -c '%F %s' "$f")"
			for name in phase0_tag phase0_n note; do
				catattr "$name" "$f" > /tmp/bfs0-attr.txt 2> /dev/null \
					&& echo "  $name $(md5sum < /tmp/bfs0-attr.txt)"
			done
		done
		for q in 'phase0_tag==t3' 'name==same' 'phase0_n>1500' \
				'size>0' 'name==phase0_m'; do
			echo "query $q"
			query -v "$1" "$q" | LC_ALL=C sort
		done
	)
}

# checkfs; the error lines (the ones naming an inode) go to the serial port.
check() {
	label=$1
	shift
	checkfs "$@" > /tmp/bfs0-check.txt 2>&1
	result=$?
	grep "inode =" /tmp/bfs0-check.txt > /tmp/bfs0-errors.txt
	lines "$label:" /tmp/bfs0-errors.txt
	step "$label" $result
	say "$label errors $(wc -l < /tmp/bfs0-errors.txt)"
}

if [ "$MODE" = fill ]; then
	mount -t bfs $A $MA
	step mount $?
	mkindex -d $MA -t string phase0_tag
	step mkindex-tag $?
	mkindex -d $MA -t int32 phase0_n
	step mkindex-n $?

	mkdir $MA/big $MA/a $MA/b $MA/c
	for d in a b c; do echo $d > $MA/$d/same; done
	echo m > $MA/phase0_m
	echo small > $MA/phase0_small
	addattr -t string note hello $MA/phase0_small
	step small-attr $?

	# 2000 files: a B+tree of several levels in big and in the indices.
	i=0
	while [ $i -lt 2000 ]; do
		f=$MA/big/f$i
		echo $i > $f
		addattr -t string phase0_tag t$((i % 10)) $f
		addattr -t int32 phase0_n $i $f
		i=$((i + 1))
	done
	say "created $(ls $MA/big | wc -l)"
	# A value longer than an index key: indexed by its first 255 bytes.
	addattr -t string phase0_tag "$(head -c 3000 /dev/zero | tr '\0' x)" \
		$MA/big/f10
	step long-attr $?

	# Delete nine of every ten: the leaves of big and of the indices run
	# nearly empty and are merged.
	i=0
	while [ $i -lt 2000 ]; do
		[ $((i % 10)) -ne 0 ] && rm $MA/big/f$i
		i=$((i + 1))
	done
	say "left $(ls $MA/big | wc -l)"
	sync

	check check-mounted -c $MA
	manifest $MA > /tmp/bfs0-m1.txt
	unmount $MA
	step unmount $?
	mount -t bfs $A $MA
	step remount $?
	manifest $MA > /tmp/bfs0-m2.txt
	cmp /tmp/bfs0-m1.txt /tmp/bfs0-m2.txt
	step compare $?
	say "manifest lines $(wc -l < /tmp/bfs0-m1.txt)"
	check check-remounted -c $MA

	# A mounted volume keeps its super block in memory: the disk job must
	# refuse it.
	$HERE/bfs0-rename $A phase0-mounted > /tmp/bfs0-rename.txt 2>&1
	say "rename-mounted $? $(cat /tmp/bfs0-rename.txt)"

	unmount $MA
	step unmount-2 $?
	$HERE/bfs0-rename $A phase0-renamed > /tmp/bfs0-rename.txt 2>&1
	say "rename-unmounted $? $(cat /tmp/bfs0-rename.txt)"
	mount -t bfs $A $MA
	step mount-renamed $?
	unmount $MA
	step unmount-3 $?
	sync
	say done
	exit 0
fi

if [ "$MODE" = broken ]; then
	# Disk B first: if reading it hangs, the host sees which step.
	mount -t bfs $B $MB
	step b-mount $?
	say "b-step ls"
	ls $MB/big > /tmp/bfs0-ls.txt 2>&1
	say "b-ls $? $(wc -l < /tmp/bfs0-ls.txt)"
	say "b-step query"
	query -v $MB 'name==same' > /tmp/bfs0-q.txt 2>&1
	say "b-query $? $(wc -l < /tmp/bfs0-q.txt)"
	say "b-step check"
	check b-check -c $MB
	unmount $MB
	step b-unmount $?
	say "b done"

	mount -t bfs $A $MA
	step a-mount $?
	query -v $MA 'name==phase0_m' > /tmp/bfs0-q.txt 2>&1
	say "a-query-before $? $(cat /tmp/bfs0-q.txt | tr '\n' ' ')"
	listattr $MA/phase0_small > /tmp/bfs0-l.txt 2>&1
	say "a-listattr $? $(cat /tmp/bfs0-l.txt | tr '\n' ' ')"
	check a-check -c $MA
	check a-repair $MA
	check a-check-after -c $MA
	query -v $MA 'name==phase0_m' > /tmp/bfs0-q.txt 2>&1
	say "a-query-after $? $(cat /tmp/bfs0-q.txt | tr '\n' ' ')"
	unmount $MA
	step a-unmount $?
	sync
	say done
	exit 0
fi

say "no mode"
say done
