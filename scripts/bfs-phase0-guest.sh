#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Guest half of scripts/bfs-phase0-test.py. The mode file next to this
# script says what to do:
#   fill    fill the BFS disk (files, attributes, indices, deletes), checkfs,
#           remount and compare, then rename it while mounted (must fail) and
#           unmounted (must work)
#   broken  disk A has a stale and a missing index entry, an attribute
#           that runs past its inode and one whose name has no null byte:
#           checkfs on a read-only mount must report them and write nothing,
#           checkfs must repair them; disk B has leaves that loop, an inner
#           node that points back at the root, a looping duplicate chain, a
#           broken duplicate array and a free list that points at a live
#           leaf: reading must end with an error, not hang or crash, and new
#           files must not overwrite old ones
#   grow    disk A has an empty name index and a file whose blocks are
#           marked free: the repair must make the index grow without taking
#           those blocks; disk B has a folder whose leaves end too early:
#           the repair must leave the block bitmap alone and say so; disk D
#           has folders that cannot be opened: they must stay
#   repair-crash  checkfs repairs many index entries; the host kills QEMU
#           while it runs
#   churn   create and delete in a deep directory without end; the host
#           kills QEMU in the middle
#   after-crash  mount (the log is replayed), check, repair, check again
# Lines go to the serial port as "bfs0: ...".

HERE=/boot/home/users/user
say() { echo "bfs0: $*" > /dev/dprintf 2> /dev/null; }
step() { if [ "$2" -eq 0 ]; then say "$1 ok"; else say "$1 fail $2"; fi; }
# Every line of a file, one serial line each, with a prefix.
lines() { while IFS= read -r line; do say "$1 $line"; done < "$2"; }

# A launch job may start with a short PATH; xargs runs rm and touch
# through it.
PATH=/bin:/boot/system/bin:/boot/system/non-packaged/bin:/boot/system/apps
export PATH
# The rename tool's own line (the disk job also prints to stdout).
renamed() { grep '^rename ' /tmp/bfs0-rename.txt | tail -1; }

# /bin/sh is POSIX: a failed redirection on a special builtin (":",
# "exec") ends the script, so files are created with "true >", and an end
# before "done" says so instead of looking like a hang.
trap 'say "exit $?"' EXIT

MODE=$(cat $HERE/bfs0-mode 2> /dev/null)
say "start $MODE"
say "tools $(command -v xargs rm touch query | tr '\n' ' ')"
sleep 20

A=/dev/disk/ata/0/slave/raw
B=/dev/disk/ata/1/master/raw
D=/dev/disk/ata/1/slave/raw
MA=$HERE/bfs0-a
MB=$HERE/bfs0-b
MD=$HERE/bfs0-d
mkdir -p $MA $MB $MD
SYSLOG=/boot/system/var/log/syslog
# How often the syslog says a walk through the leaves had to stop.
stops() { grep -c "the leaves do not end" $SYSLOG 2> /dev/null; }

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
	# The kernel says "CheckVisitor didn't run through" when a run ended
	# before it saw every file (CheckVisitor::StopChecking()).
	stops=$(grep -c "didn't run through" $SYSLOG)
	checkfs "$@" > /tmp/bfs0-check.txt 2>&1
	result=$?
	grep "inode =" /tmp/bfs0-check.txt > /tmp/bfs0-errors.txt
	lines "$label:" /tmp/bfs0-errors.txt
	step "$label" $result
	say "$label errors $(wc -l < /tmp/bfs0-errors.txt)"
	# Its own words when it could not see everything, or left something
	# broken: a repair must then not end as if all were well.
	if grep -q "Not every file or folder could be read" /tmp/bfs0-check.txt
	then
		say "$label incomplete yes"
	else
		say "$label incomplete no"
	fi
	if grep -q "Not everything could be repaired" /tmp/bfs0-check.txt; then
		say "$label unrepaired yes"
	else
		say "$label unrepaired no"
	fi
	# The syslog daemon writes a moment later.
	sleep 2
	if [ "$(grep -c "didn't run through" $SYSLOG)" -gt "$stops" ]; then
		say "$label through no"
	else
		say "$label through yes"
	fi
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
	# The only file of this size: break_disk_a() needs an entry in the size
	# index that is no duplicate link.
	printf %0777d 0 > $MA/phase0_size
	# For disk D: a file whose inode name the host changes, and an empty
	# folder whose stream the host breaks.
	true > $MA/phase0_mm
	mkdir $MA/brokendir
	# For disk H: folders and a file that cannot be opened. For disk D: two
	# files whose entries lead nowhere.
	mkdir $MA/keepdir $MA/keepdir/sub $MA/lostdir
	i=0
	while [ $i -lt 5 ]; do
		echo keep$i > $MA/keepdir/k$i
		echo keep$i > $MA/keepdir/sub/s$i
		i=$((i + 1))
	done
	echo lost > $MA/lostdir/inside
	echo lost > $MA/lostfile
	echo gone > $MA/gone_del
	echo gone > $MA/gone_out
	# A small folder for the host to break a key length in.
	mkdir $MA/badkey
	i=0
	while [ $i -lt 30 ]; do
		true > $MA/badkey/k$i
		i=$((i + 1))
	done
	# note is indexed: when the host breaks it, checkfs must also take its
	# index entry out.
	mkindex -d $MA -t string note
	step mkindex-note $?
	addattr -t string note hello $MA/phase0_small
	step small-attr $?
	# For disk B: two values with 140 files each, two chains of two
	# duplicate nodes whose counts the host breaks; and two folders whose
	# parent fields the host points at each other.
	mkindex -d $MA -t string phase0_dr
	step mkindex-dr $?
	mkdir $MA/dupr $MA/pa $MA/pb
	i=0
	while [ $i -lt 140 ]; do
		true > $MA/dupr/r$i
		addattr -t string phase0_dr x $MA/dupr/r$i
		true > $MA/dupr/s$i
		addattr -t string phase0_dr y $MA/dupr/s$i
		i=$((i + 1))
	done
	say "dupr $(query -v $MA 'phase0_dr==x' | wc -l) $(query -v $MA 'phase0_dr==y' | wc -l)"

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

	# Haiku indexes the bytes of a write at position 0, not the whole
	# attribute: a shorter rewrite without O_TRUNC, of an attribute in the
	# inode and of one stored as a file (f10, 3000 bytes), and a write at
	# position 8 only. checkfs must not call these index entries wrong.
	addattr -t string phase0_tag "$(head -c 100 /dev/zero | tr '\0' y)" \
		$MA/phase0_small
	$HERE/bfs0-tool attr-short $MA/phase0_small phase0_tag
	step attr-short-small $?
	$HERE/bfs0-tool attr-short $MA/big/f10 phase0_tag
	step attr-short-file $?
	$HERE/bfs0-tool attr-pos $MA/phase0_m phase0_tag
	step attr-pos $?
	# A number indexed with 4 bytes, then made longer at position 4.
	addattr -t int32 phase0_n 4242 $MA/phase0_m
	$HERE/bfs0-tool attr-extend $MA/phase0_m phase0_n
	step attr-extend $?

	# A float index with NaN values among others, over several leaves: a
	# walk through it must not take NaN for a loop. The values come in a
	# mixed order (i * 37 mod 300), so later keys also land left of a NaN.
	mkindex -d $MA -t float phase0_f
	mkdir $MA/floats
	i=0
	while [ $i -lt 300 ]; do
		true > $MA/floats/x$i
		if [ $((i % 7)) -eq 0 ]; then
			addattr -t float phase0_f nan $MA/floats/x$i
		else
			addattr -t float phase0_f $(( (i * 37) % 300 )).5 \
				$MA/floats/x$i
		fi
		i=$((i + 1))
	done
	stopsf=$(stops)
	query -v $MA 'phase0_f>-1' > /tmp/bfs0-qf.txt 2>&1
	say "float-query $? $(wc -l < /tmp/bfs0-qf.txt)"
	say "float-stops $(( $(stops) - stopsf ))"

	# Attributes for the host to break: one name loses its null byte.
	echo nul > $MA/phase0_nul
	addattr -t string nulname abc $MA/phase0_nul
	addattr -t string keepme yes $MA/phase0_nul
	step nul-attrs $?

	# 20000 empty files: one size index key with 20000 duplicates. checkfs
	# must stay fast, and writes during it must not wait long.
	mkdir $MA/dups
	(cd $MA/dups && seq 1 20000 | xargs touch)
	say "dups $(ls $MA/dups | wc -l)"
	touch /tmp/bfs0-w
	rm -f /tmp/bfs0-wt
	(
		while [ -f /tmp/bfs0-w ]; do
			s=$(date +%s%N)
			echo x > $MA/phase0_w
			sync
			e=$(date +%s%N)
			echo $(( (e - s) / 1000000 )) >> /tmp/bfs0-wt
			sleep 1
		done
	) &
	t0=$(date +%s)
	check dups-check -c $MA
	t1=$(date +%s)
	rm -f /tmp/bfs0-w
	sleep 2
	# checkfs holds the journal for the whole check (as in Haiku), so a
	# write waits until the check is over. The wait is printed, not judged.
	say "dups-check seconds $((t1 - t0))"
	say "dups-write-max-ms $(sort -n /tmp/bfs0-wt | tail -1)"
	rm $MA/phase0_w
	rm -rf $MA/dups
	step dups-remove $?

	# A deep tree: 1500 names of 200 bytes, about four to a leaf, six
	# levels. Delete half, then half of the rest, put a quarter back, while
	# readers list and query the folder and a slow reader walks it.
	mkdir $MA/deep
	i=0
	while [ $i -lt 1500 ]; do
		true > $MA/deep/n$(printf %0199d $i)
		i=$((i + 1))
	done
	say "deep $(ls $MA/deep | wc -l)"
	stops0=$(stops)
	touch /tmp/bfs0-r
	rm -f /tmp/bfs0-rerr /tmp/bfs0-rdup
	for k in 1 2 3; do
		(
			while [ -f /tmp/bfs0-r ]; do
				ls -f $MA/deep > /tmp/bfs0-r$k.txt 2>&1 \
					|| echo "ls $k" >> /tmp/bfs0-rerr
				[ "$(sort /tmp/bfs0-r$k.txt | uniq -d | wc -l)" -eq 0 ] \
					|| echo "ls $k" >> /tmp/bfs0-rdup
			done
		) &
	done
	(
		while [ -f /tmp/bfs0-r ]; do
			query -v $MA 'name==n0*' > /tmp/bfs0-rq.txt 2>&1 \
				|| echo query >> /tmp/bfs0-rerr
		done
	) &
	$HERE/bfs0-tool slowdir $MA/deep 90 > /tmp/bfs0-slow.txt 2>&1 &
	slow=$!
	sleep 2
	deep_list() {
		i=0
		while [ $i -lt 1500 ]; do
			[ $((i % $1)) -eq $2 ] && echo $MA/deep/n$(printf %0199d $i)
			i=$((i + 1))
		done
	}
	deep_list 2 1 | xargs rm
	step deep-rm-half $?
	deep_list 4 2 | xargs rm
	step deep-rm-quarter $?
	deep_list 4 2 | xargs touch
	step deep-reinsert $?
	wait $slow
	rm -f /tmp/bfs0-r
	sleep 3
	say "deep-readers errors $(cat /tmp/bfs0-rerr 2> /dev/null | wc -l) doubles $(cat /tmp/bfs0-rdup 2> /dev/null | wc -l)"
	say "deep-$(cat /tmp/bfs0-slow.txt)"
	say "deep-stops $(( $(stops) - stops0 ))"
	say "deep left $(ls $MA/deep | wc -l)"
	check deep-check -c $MA

	# Thin a copy down to one name and back: parents run empty.
	mkdir $MA/thin
	i=0
	while [ $i -lt 400 ]; do
		true > $MA/thin/n$(printf %0199d $i)
		i=$((i + 1))
	done
	ls $MA/thin | tail -n +2 | (cd $MA/thin && xargs rm)
	say "thin-one $(ls $MA/thin | wc -l)"
	check thin-check -c $MA
	i=0
	while [ $i -lt 100 ]; do
		true > $MA/thin/m$(printf %0199d $i)
		i=$((i + 1))
	done
	say "thin-again $(ls $MA/thin | wc -l)"
	sync

	# A file that is deleted while it is still open keeps its inode, and
	# its attribute stays in the index until it is closed: checkfs must
	# not call that entry stale. After the close the entry is gone.
	true > $MA/unlinked
	addattr -t int32 phase0_n 99999 $MA/unlinked
	exec 3< $MA/unlinked
	rm $MA/unlinked
	say "unlinked-open $(query -v $MA 'phase0_n==99999' | wc -l)"
	check unlinked-check -c $MA
	exec 3<&-
	sync
	check unlinked-closed -c $MA
	say "unlinked-query $(query -v $MA 'phase0_n==99999' | wc -l)"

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
	say "rename-mounted $? $(renamed)"

	unmount $MA
	step unmount-2 $?
	# Straight to the file system: its own checks of the name. Empty, 32
	# bytes (one more than fits), 42 bytes of UTF-8, a cut sequence, an
	# overlong '/', and a UTF-16 surrogate. Each is refused; the name stays.
	for case in "empty:" \
			"long:abcdefghijklmnopqrstuvwxyz012345" \
			"utf8long:€€€€€€€€€€€€€€" \
			"cut:ab$(printf '\342\202')" \
			"overlong:a$(printf '\340\200\257')b" \
			"surrogate:a$(printf '\355\240\200')b"; do
		$HERE/bfs0-rename --kernel $A "${case#*:}" > /tmp/bfs0-rename.txt 2>&1
		say "rename-k-${case%%:*} $? $(renamed)"
	done
	# The disk system cuts a long name at a character, turns '/' into '-'
	# and refuses an empty name.
	$HERE/bfs0-rename $A "" > /tmp/bfs0-rename.txt 2>&1
	say "rename-empty $? $(renamed)"
	$HERE/bfs0-rename $A "€€€€€€€€€€€€€€" > /tmp/bfs0-rename.txt 2>&1
	say "rename-utf8 $? $(renamed)"
	$HERE/bfs0-rename $A "a/b" > /tmp/bfs0-rename.txt 2>&1
	say "rename-slash $? $(renamed)"
	# Without the validation: a name that does not fit must be refused,
	# never cut inside a character.
	$HERE/bfs0-rename --raw $A "€€€€€€€€€€€€€€" > /tmp/bfs0-rename.txt 2>&1
	say "rename-raw $? $(renamed)"
	$HERE/bfs0-rename $A phase0-renamed > /tmp/bfs0-rename.txt 2>&1
	say "rename-unmounted $? $(renamed)"
	mount -t bfs $A $MA
	step mount-renamed $?
	unmount $MA
	step unmount-3 $?

	# Disk E (second disk of this boot): a volume made without indices,
	# where the host gave d/f1 another name in its inode. checkfs fixes the
	# name although there is no name index to update.
	if [ -e $B ]; then
		mount -t bfs $B $MB
		step e-mount $?
		check e-check -c $MB
		check e-repair $MB
		check e-check-after -c $MB
		say "e-ls $(ls $MB/d | tr '\n' ' ')"
		unmount $MB
		step e-unmount $?
	fi
	sync
	say done
	exit 0
fi

if [ "$MODE" = broken ]; then
	# The host left disk B marked as not cleanly unmounted: the file
	# system itself refuses the rename (without the Storage Kit's checks).
	say "at HERE/bfs0-rename --kernel B dirty-name /tmp/bfs0"
	$HERE/bfs0-rename --kernel $B dirty-name > /tmp/bfs0-rename.txt 2>&1
	say "b-rename-dirty $? $(renamed)"
	# Disk B first: if reading it hangs, the host sees which step.
	say "at mount -t bfs B MB"
	mount -t bfs $B $MB
	step b-mount $?
	say "at HERE/bfs0-rename --kernel B mounted-name /tmp/bf"
	$HERE/bfs0-rename --kernel $B mounted-name > /tmp/bfs0-rename.txt 2>&1
	say "b-rename-mounted $? $(renamed)"
	# A key length in badkey runs past its node: a new file there fails,
	# the volume stays writable.
	say "at MB/badkey/new1 2 /dev/null"
	true > $MB/badkey/new1 2> /dev/null
	say "b-badkey-create $?"
	say "at ls MB/badkey /dev/null 21"
	ls $MB/badkey > /dev/null 2>&1
	# readdir returns the error for the whole batch (as Haiku): a listing
	# that stops with an error, not one that looks complete.
	say "b-badkey-ls $?"
	say "at MB/badkey-other"
	true > $MB/badkey-other
	step b-other-create $?
	say "b-step ls"
	ls $MB/big > /tmp/bfs0-ls.txt 2>&1
	say "b-ls $? $(wc -l < /tmp/bfs0-ls.txt)"
	say "b-step query"
	query -v $MB 'name==same' > /tmp/bfs0-q.txt 2>&1
	say "b-query $? $(wc -l < /tmp/bfs0-q.txt)"
	say "b-step query-root"
	query -v $MB 'phase0_n==5' > /tmp/bfs0-q.txt 2>&1
	say "b-query-root $? $(wc -l < /tmp/bfs0-q.txt)"
	say "b-step query-chain"
	query -v $MB 'phase0_tag==t0' > /tmp/bfs0-q.txt 2>&1
	say "b-query-chain $? $(wc -l < /tmp/bfs0-q.txt)"
	say "b-step free"
	ls $MB/deep > /tmp/bfs0-f1.txt
	i=0
	while [ $i -lt 100 ]; do
		true > $MB/deep/new$i
		i=$((i + 1))
	done
	say "at ls MB/deep grep -v new /tmp/bfs0-f2.txt"
	ls $MB/deep | grep -v '^new' > /tmp/bfs0-f2.txt
	say "at cmp /tmp/bfs0-f1.txt /tmp/bfs0-f2.txt"
	cmp /tmp/bfs0-f1.txt /tmp/bfs0-f2.txt
	step b-free-keeps $?
	say "at say b-free-new ls MB/deep grep -c new"
	say "b-free-new $(ls $MB/deep | grep -c '^new')"
	# The host pointed the free list of phase0_tag at a live duplicate node
	# (the second of t0's chain). New values split its leaf: the new node
	# must come from the end of the tree, never from that list.
	say "b-step free-dup"
	mkdir $MB/fl
	i=0
	while [ $i -lt 150 ]; do
		true > $MB/fl/u$i
		addattr -t string phase0_tag u$i $MB/fl/u$i
		i=$((i + 1))
	done
	say "at say b-free-dup query -v MB phase0_tagu 2 /dev/nu"
	say "b-free-dup $(query -v $MB 'phase0_tag==u*' 2> /dev/null | wc -l)"
	# A link in thin's tree leads back to its root: moving thin to another
	# folder rewrites its ".." entry, which must fail at once rather than
	# hang with the folder locked.
	say "b-step cycle"
	mkdir $MB/cycdest
	circles=$(grep -c "links in a circle" $SYSLOG)
	t0=$(date +%s)
	say "at mv MB/thin MB/cycdest/ /dev/null 21"
	mv $MB/thin $MB/cycdest/ > /dev/null 2>&1
	result=$?
	t1=$(date +%s)
	sleep 3
	say "at say b-cycle-mv result seconds t1 - t0 circles gr"
	say "b-cycle-mv $result seconds $((t1 - t0)) circles $(( $(grep -c 'links in a circle' $SYSLOG) - circles ))"
	say "at say b-cycle-stays ls -d MB/thin 2 /dev/null wc -"
	say "b-cycle-stays $(ls -d $MB/thin 2> /dev/null | wc -l) $(ls $MB/cycdest | wc -l)"
	# The host gave the first duplicate node of phase0_dr "x" and "y" one
	# value each, and the second a count of 0x100000001 ("x") or 0 ("y").
	# Removing that value empties the first node, which reads the second:
	# refused, both chains unchanged.
	say "b-step dup-count"
	bad=$(grep -c "bad duplicate neighbour" $SYSLOG)
	while read -r name; do
		rmattr phase0_dr "$MB/dupr/$name"
	done < $HERE/bfs0-dupname
	sleep 3
	say "at say b-dup-refused grep -c bad duplicate neighbou"
	say "b-dup-refused $(( $(grep -c 'bad duplicate neighbour' $SYSLOG) - bad ))"
	# pa and pb name each other as parent: moving a file into pa walks up
	# from it and must stop.
	say "b-step parents"
	circles=$(grep -c "parent folders above inode" $SYSLOG)
	say "at MB/parent-move"
	true > $MB/parent-move
	t0=$(date +%s)
	say "at mv MB/parent-move MB/pa/ /dev/null 21"
	mv $MB/parent-move $MB/pa/ > /dev/null 2>&1
	result=$?
	t1=$(date +%s)
	sleep 3
	say "at say b-parents-mv result seconds t1 - t0 circles"
	say "b-parents-mv $result seconds $((t1 - t0)) circles $(( $(grep -c 'parent folders above inode' $SYSLOG) - circles ))"
	say "b-step check"
	check b-check -c $MB
	say "at unmount MB"
	unmount $MB
	step b-unmount $?
	# A repair run that cannot read badkey's and big's trees must leave the
	# block bitmap alone: it is read from the device, unmounted, before and
	# after.
	say "b-step repair"
	read -r skip count < $HERE/bfs0-bitmap
	dd if=$B bs=512 skip=$skip count=$count 2> /dev/null | md5sum \
		> /tmp/bfs0-bm1.txt
	mount -t bfs $B $MB
	step b-mount-repair $?
	check b-repair $MB
	unmount $MB
	step b-unmount-repair $?
	dd if=$B bs=512 skip=$skip count=$count 2> /dev/null | md5sum \
		> /tmp/bfs0-bm2.txt
	cmp -s /tmp/bfs0-bm1.txt /tmp/bfs0-bm2.txt
	step b-bitmap-same $?
	say "b-bitmap $count sectors $(cut -c1-12 /tmp/bfs0-bm1.txt) $(cut -c1-12 /tmp/bfs0-bm2.txt)"
	say "b done"

	# Read-only: checkfs (repair asked) reports, and writes nothing.
	say "at md5sum A /tmp/bfs0-md5a.txt"
	md5sum < $A > /tmp/bfs0-md5a.txt
	say "at mount -ro -t bfs A MA"
	mount -ro -t bfs $A $MA
	step a-mount-ro $?
	say "at check a-ro MA"
	check a-ro $MA
	say "at unmount MA"
	unmount $MA
	say "at md5sum A /tmp/bfs0-md5b.txt"
	md5sum < $A > /tmp/bfs0-md5b.txt
	say "at cmp /tmp/bfs0-md5a.txt /tmp/bfs0-md5b.txt"
	cmp /tmp/bfs0-md5a.txt /tmp/bfs0-md5b.txt
	step a-ro-unchanged $?

	say "at mount -t bfs A MA"
	mount -t bfs $A $MA
	step a-mount $?
	say "at query -v MA namephase0_m /tmp/bfs0-q.txt 21"
	query -v $MA 'name==phase0_m' > /tmp/bfs0-q.txt 2>&1
	say "a-query-before $? $(cat /tmp/bfs0-q.txt | tr '\n' ' ')"
	say "at say a-note-before query -v MA notehello 2 /dev/n"
	say "a-note-before $(query -v $MA 'note==hello' 2> /dev/null | wc -l)"
	say "at listattr MA/phase0_small /tmp/bfs0-l.txt 21"
	listattr $MA/phase0_small > /tmp/bfs0-l.txt 2>&1
	say "a-listattr $? $(cat /tmp/bfs0-l.txt | tr '\n' ' ')"
	say "at check a-check -c MA"
	check a-check -c $MA
	say "at check a-repair MA"
	check a-repair $MA
	say "at check a-check-after -c MA"
	check a-check-after -c $MA
	say "at query -v MA namephase0_m /tmp/bfs0-q.txt 21"
	query -v $MA 'name==phase0_m' > /tmp/bfs0-q.txt 2>&1
	say "a-query-after $? $(cat /tmp/bfs0-q.txt | tr '\n' ' ')"
	say "at listattr MA/phase0_nul /tmp/bfs0-l.txt 21"
	listattr $MA/phase0_nul > /tmp/bfs0-l.txt 2>&1
	say "a-nul-listattr $? $(cat /tmp/bfs0-l.txt | tr '\n' ' ')"
	# phase0_n was rebuilt as a whole: 200 files in big and phase0_m.
	say "at say a-n-after query -v MA phase0_n0 2 /dev/null"
	say "a-n-after $(query -v $MA 'phase0_n>=0' 2> /dev/null | wc -l)"
	say "at say a-note-after query -v MA notehello 2 /dev/nu"
	say "a-note-after $(query -v $MA 'note==hello' 2> /dev/null | wc -l)"
	say "at unmount MA"
	unmount $MA
	step a-unmount $?

	# Disk D: phase0_mm has another name in its inode and its name index
	# entry is stale; two entries lead to a deleted inode and to a block
	# outside the volume, and must go.
	say "at mount -t bfs D MD"
	mount -t bfs $D $MD
	step d-mount $?
	say "at say d-mm-before query -v MD namephase0_mm 2 /dev"
	say "d-mm-before $(query -v $MD 'name==phase0_mm' 2> /dev/null | wc -l)"
	notrepaired=$(grep -c "not repaired in this run" $SYSLOG)
	say "at check d-check -c MD"
	check d-check -c $MD
	say "at check d-repair MD"
	check d-repair $MD
	say "at check d-repair2 MD"
	check d-repair2 $MD
	say "at check d-check-after -c MD"
	check d-check-after -c $MD
	# The syslog daemon writes a moment later.
	sleep 3
	say "at say d-not-repaired grep -c not repaired in this"
	say "d-not-repaired $(( $(grep -c 'not repaired in this run' $SYSLOG) - notrepaired ))"
	# The host made the key length of big's root (an inner node) one byte
	# shorter than its last key. Three of every four of the first 120
	# files are deleted, so leaves drop below a quarter full and a merge
	# is tried; it would take a key out of that root, so it must leave it
	# alone. A delete that would change the root (one that empties a leaf)
	# is refused, which is allowed: the count says how many went through,
	# and the host checks the root is unchanged and a thin leaf is left.
	say "at ls MD/big head -120 awk NR 4 0 /tmp/bfs0-merge.t"
	ls $MD/big | head -120 | awk 'NR % 4 != 0' > /tmp/bfs0-merge.txt
	removed=0
	while read -r name; do
		rm "$MD/big/$name" 2> /dev/null && removed=$((removed + 1))
	done < /tmp/bfs0-merge.txt
	say "at say d-merge-removed removed"
	say "d-merge-removed $removed"
	say "at say d-merge-left ls MD/big wc -l"
	say "d-merge-left $(ls $MD/big | wc -l)"
	say "at check d-merge-check -c MD"
	check d-merge-check -c $MD
	say "at say d-mm-after query -v MD namephase0_mm 2 /dev/"
	say "d-mm-after $(query -v $MD 'name==phase0_mm' 2> /dev/null | wc -l)"
	say "at say d-xx-after query -v MD namephase0_xx 2 /dev/"
	say "d-xx-after $(query -v $MD 'name==phase0_xx' 2> /dev/null | wc -l)"
	say "at unmount MD"
	unmount $MD
	step d-unmount $?
	say "at sync"
	sync
	say "at say done"
	say done
	exit 0
fi

if [ "$MODE" = grow ]; then
	# Nothing is written before the repair: the host marked blocks as free
	# that are in use.
	mount -t bfs $A $MA
	step f-mount $?
	say "f-query $(query -v $MA 'name==n0*' 2> /dev/null | wc -l)"
	check f-repair $MA
	check f-check-after -c $MA
	say "f-names $(find $MA -name 'n0*' | wc -l) $(query -v $MA 'name==n0*' | wc -l)"
	say "f-deep $(ls $MA/deep | wc -l)"
	say "f-small $(cat $MA/phase0_small)"
	unmount $MA
	step f-unmount $?

	mount -t bfs $B $MB
	step g-mount $?
	check g-check -c $MB
	check g-repair $MB
	unmount $MB
	step g-unmount $?

	mount -t bfs $D $MD
	step h-mount $?
	check h-check -c $MD
	check h-repair $MD
	unmount $MD
	step h-unmount $?
	sync
	say done
	exit 0
fi

if [ "$MODE" = repair-crash ]; then
	mount -t bfs $A $MA
	step c-mount $?
	say "repair running"
	checkfs $MA > /tmp/bfs0-check.txt 2>&1
	say "repair finished $?"
	sleep 600
fi

if [ "$MODE" = churn ]; then
	mount -t bfs $A $MA
	step c-mount $?
	mkdir -p $MA/churn
	say "churn running"
	round=0
	while true; do
		i=0
		while [ $i -lt 300 ]; do
			true > $MA/churn/c$round-$(printf %0180d $i)
			i=$((i + 1))
		done
		(cd $MA/churn && ls | awk 'NR % 3 != 0' | xargs rm)
		round=$((round + 1))
		[ $((round % 4)) -eq 0 ] && rm -f $MA/churn/*
	done
fi

if [ "$MODE" = after-crash ]; then
	mount -t bfs $A $MA
	step c-mount $?
	say "c-deep $(ls $MA/deep | wc -l)"
	say "c-query $(query -v $MA 'name==n0*' | wc -l)"
	if [ -d $MA/churn ]; then
		say "c-churn-ls $(ls $MA/churn | wc -l)"
		say "c-churn-query $(query -v $MA 'name==c*' | wc -l)"
	fi
	# What checkfs -c finds stale in the name index, from the kernel's own
	# line of this check only (none: nothing stale).
	stalebefore=$(grep -c 'index "name": [0-9]* entries name a node' $SYSLOG)
	check c-check -c $MA
	sleep 3
	stale=$(grep 'index "name": [0-9]* entries name a node' $SYSLOG \
		| tail -n +$((stalebefore + 1)) | tail -1 \
		| sed 's/.*index "name": \([0-9]*\) entries.*/\1/')
	say "c-stale ${stale:-0}"
	check c-repair $MA
	check c-check-after -c $MA
	say "c-query-after $(query -v $MA 'name==n0*' | wc -l)"
	unmount $MA
	step c-unmount $?
	sync
	say done
	exit 0
fi

say "no mode"
say done
