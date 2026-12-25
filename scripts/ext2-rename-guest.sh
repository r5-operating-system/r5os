#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check of an ext4 volume: renames and removals (#5748), files that were
# cut and got longer, writes next to a hole (#5892), and long symlinks. The
# full list of cases is in scripts/quality/ext2_volume.py; here a few of them run on the
# real kernel.
#
#   truncate -s 1G ext4.img                (room for a file of 320 MB)
#   mke2fs -q -t ext4 -O ^orphan_file ext4.img
#   truncate -s 1M holes                    (files that have only holes)
#   debugfs -w -R "write holes holes1" ext4.img
#   debugfs -w -R "write holes holes2" ext4.img
#   seq 1 1600 > part                       (blocks 0 to 7 of 1 KB)
#   debugfs -w -R "write part part" ext4.img
#   debugfs -w -R "punch part 1 1" ext4.img
#   seq 100000 130000 > comb                (starts with a hole, 25 extents)
#   debugfs -w -R "write comb comb" ext4.img
#   for i in $(seq 0 2 48); do
#     debugfs -w -R "punch comb $i $i" ext4.img
#   done
#   debugfs -R "cat comb" ext4.img | sha256sum > comb.sum
#   debugfs -w -R "write comb.sum comb.sum" ext4.img
#   TRTEST_ROOT=scripts/ext2-rename-guest.sh TRTEST_DISKS=ext4.img \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#   e2fsck -fn ext4.img          (must find nothing)
#
# Once more with "-t ext3 -O ^orphan_file" instead: an ext3 volume lists the
# blocks of a file in another way. And once with "-t ext4 -b 1024
# -O ^orphan_file": only with blocks smaller than a page has a page of "part"
# both data and a hole.
#
# It runs as root before Sign in. Every result is one line
# "trtest: ext2 PASS|FAIL <what>" on the serial port, and the last one is
# "trtest: ext2 done".

PATH=/boot/system/bin:/bin:$PATH
export PATH
card=/ext4test
say() { echo "trtest: ext2 $*" > /dev/dprintf 2> /dev/null; }
is() {
	# is WHAT FOUND WANTED
	if [ "$2" = "$3" ]; then
		say "PASS $1"
	else
		say "FAIL $1: '$2', expected '$3'"
	fi
}
# try COMMAND...: "ok", or the error text of the system call
try() {
	if text=$("$@" 2>&1); then
		echo ok
	else
		echo "${text##*: }"
	fi
}
# move FROM TO: rename(2), never into TO
move() { try mv -T "$1" "$2"; }

mkdir -p $card
mounted=no
for dev in $(find /dev/disk/virtual -name raw 2> /dev/null); do
	if mount -t ext2 "$dev" $card > /dev/null 2>&1; then
		mounted=$dev
		break
	fi
done
if [ "$mounted" = no ]; then
	say "FAIL no ext4 disk could be mounted"
	say "done"
	exit 1
fi
cd $card || exit 1

mkdir src src/sub full full/y empty a a/b p1 p1/d1 p1/d2 big
echo f1 > src/f1
echo inner > src/sub/inner
echo x > full/x
echo z > full/y/z
echo f > f
echo g > g
echo deep > a/b/deep
i=0
while [ $i -lt 400 ]; do
	: > "big/a_rather_long_file_name_$i"
	i=$((i + 1))
done

is "folder over a full folder" "$(move src full)" "Directory not empty"
is "its files are still there" "$(cat full/x full/y/z src/f1 | tr '\n' ' ')" \
	"x z f1 "
is "remove a full folder" "$(try rmdir full)" "Directory not empty"
is "folder over an empty folder" "$(move p1/d1 p1/d2)" ok
is "folder over an empty folder elsewhere" "$(move src empty)" ok
is "with its files" "$(cat empty/f1 empty/sub/inner | tr '\n' ' ')" "f1 inner "
is "file over a file" "$(move f g)" ok
is "the new content" "$(cat g)" f
is "a large folder elsewhere" "$(move big p1/big)" ok
is "all its files" "$(ls p1/big | wc -l | tr -d ' ')" 400
is "its parent" "$(cd p1/big/.. && ls | tr '\n' ' ')" "big d2 "
# mv itself refuses a folder into itself; so the error text differs
move a a/n > /dev/null
move a a/b/n > /dev/null
is "folder into itself" "$(cat a/b/deep)" deep

# blocks that listed those of a removed file are used again for data
i=0
while [ $i -lt 5 ]; do
	head -c 6000000 /dev/urandom > /tmp/ext2data
	cp /tmp/ext2data data$i
	[ $i -gt 0 ] && rm data$((i - 1))
	i=$((i + 1))
done
data=$(sha256sum < /tmp/ext2data)
rm /tmp/ext2data

# An extent has at most 32768 blocks, 128 MB with blocks of 4 KB.
long=$(head -c 320000000 /dev/urandom | tee long | sha256sum)
is "the size of a large file" "$(wc -c < long | tr -d ' ')" 320000000

if [ -e holes1 ]; then
	is "remove a file with holes" "$(try rm holes1)" ok
	is "replace a file with holes" "$(move full/x holes2)" ok
	is "what replaced it" "$(cat holes2)" x
else
	say "FAIL holes1 is not on the volume, see the top of this script"
fi

# The kernel keeps a map of the blocks of a file. After "sync" it knows them
# all, and it has to go on in the middle of a block. The open file keeps it.
cut_and_append() {
	head -c 300000 /tmp/ext2new > "$1"
	exec 3< "$1"
	sync
	truncate -s 100 "$1"
	tail -c 200000 /tmp/ext2new >> "$1"
	sync
	truncate -s 70001 "$1"
	tail -c 150000 /tmp/ext2new >> "$1"
	exec 3<&-
}
head -c 300000 /dev/urandom > /tmp/ext2new
cut_and_append /tmp/ext2cut
cut_and_append cut
cut=$(sha256sum < /tmp/ext2cut)
rm /tmp/ext2cut /tmp/ext2new

# The write has to fail, or its data has to be there after the new mount.
part=none
if [ -e part ]; then
	part=$(sha256sum < part)
	if printf 'written next to a hole' \
			| dd of=part bs=22 count=1 conv=notrunc 2> /dev/null; then
		part=$(sha256sum < part)
		say "a write next to a hole is accepted"
	else
		say "a write next to a hole is refused"
	fi
else
	say "FAIL part is not on the volume, see the top of this script"
fi

if [ -e comb.sum ]; then
	is "read a file that starts with a hole" "$(sha256sum < comb)" \
		"$(cat comb.sum)"
else
	say "FAIL comb is not on the volume, see the top of this script"
fi

# A target of 60 characters or more has a block of its own.
target() {
	printf "%0$1d" 0 | tr 0 t
}
for length in 59 60 61 1000; do
	is "symlink with $length characters" \
		"$(try ln -s "$(target $length)" "link$length")" ok
	is "read the symlink with $length characters" \
		"$(readlink "link$length")" "$(target $length)"
done

cd /
is "unmount" "$(try unmount $card)" ok
is "mount again" "$(try mount -t ext2 "$mounted" $card)" ok
is "read back" "$(cat $card/empty/sub/inner $card/full/y/z $card/a/b/deep \
	| tr '\n' ' ')" "inner z deep "
is "read the data back" "$(sha256sum < $card/data4)" "$data"
is "read the large file back" "$(sha256sum < $card/long)" "$long"
is "read the cut file back" "$(sha256sum < $card/cut)" "$cut"
for length in 59 60 61 1000; do
	is "read the symlink with $length characters back" \
		"$(readlink "$card/link$length")" "$(target $length)"
done
[ "$part" = none ] \
	|| is "read the file with a hole back" "$(sha256sum < $card/part)" "$part"
is "last unmount" "$(try unmount $card)" ok
sync
say "done"
