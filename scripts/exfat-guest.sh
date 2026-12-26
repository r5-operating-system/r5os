#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
#
# Mounts the second disk and runs exfat-ops. Planted by
# scripts/exfat-qemu-test.py. Lines go to the serial port.

say() { echo "exfat: $*" > /dev/dprintf 2> /dev/null; }

say start
sleep 20
DEV=""
for path in /dev/disk/virtual/virtio_block/0/raw \
	/dev/disk/virtual/virtio_block/1/raw \
	/dev/disk/ata/0/slave/raw /dev/disk/ata/1/slave/raw \
	/dev/disk/ata/0/master/raw /dev/disk/scsi/0/0/raw \
	/dev/disk/scsi/1/0/raw; do
	if [ -e "$path" ]; then
		DEV=$path
		break
	fi
done
if [ -z "$DEV" ]; then
	say "device missing"
	ls /dev/disk > /dev/dprintf 2>&1
	say done
	exit 1
fi
say "device $DEV"
ls /dev/disk/ata/0/slave > /dev/dprintf 2>&1
CARD=/boot/home/users/user/card
mkdir -p $CARD

mount_card() {
	mount -t exfat "$DEV" $CARD > /tmp/exfat-mount.txt 2>&1
	mounted=$?
	say "mount $mounted $(tr '\n' ' ' < /tmp/exfat-mount.txt)"
	if [ "$mounted" -ne 0 ]; then
		mount "$DEV" $CARD > /tmp/exfat-mount.txt 2>&1
		mounted=$?
		say "mount-auto $mounted $(tr '\n' ' ' < /tmp/exfat-mount.txt)"
	fi
	return $mounted
}

step() { if [ "$2" -eq 0 ]; then say "$1 ok"; else say "$1 fail $2"; fi; }

# n bytes of one letter
mark() { head -c "$2" /dev/zero | tr '\0' "$1"; }

if ! mount_card; then
	sync
	say done
	exit 1
fi

# A times or mode change while the data is only in the file cache must not
# lose it (review of RenkuOS/Source PR 1309). cp -a sets the times on the
# open copy. Each case is checked after an unmount and a new mount.
OPS=/boot/home/users/user/exfat-ops
chmod 755 $OPS
$OPS $CARD prepare
SRC=/tmp/exfat-vdl-src
rm -rf $SRC
mkdir -p $SRC/sub
head -c 70000 /dev/urandom > $SRC/big.bin
i=0
while [ $i -lt 40 ]; do
	echo "file $i of the tree" > $SRC/sub/f$i.txt
	i=$((i + 1))
done
touch -t 202001020304.06 $SRC/big.bin
cp -a $SRC $CARD/vdl-tree
step cp-a $?
cp -p $SRC/big.bin $CARD/vdl-times
step cp-p $?
exec 3> $CARD/vdl-touch-open
mark O 5000 >&3
touch $CARD/vdl-touch-open
exec 3>&-
exec 3> $CARD/vdl-chmod-open
mark M 5000 >&3
chmod 600 $CARD/vdl-chmod-open
exec 3>&-
mark C 5000 > $CARD/vdl-touch-closed
touch $CARD/vdl-touch-closed
mark D 5000 > $CARD/vdl-chmod-closed
chmod 600 $CARD/vdl-chmod-closed
exec 3> $CARD/vdl-mv-open
mark V 5000 >&3
mv $CARD/vdl-mv-open $CARD/vdl-mv-moved
exec 3>&-
unmount $CARD
say "vdl-unmount $?"
if ! mount_card; then
	sync
	say done
	exit 1
fi
diff -r $SRC $CARD/vdl-tree > /dev/null 2>&1
step vdl-cp-a $?
# The copies keep the time of the original.
[ ! $CARD/vdl-times -nt $SRC/big.bin ] \
	&& [ ! $CARD/vdl-times -ot $SRC/big.bin ] \
	&& [ ! $CARD/vdl-tree/big.bin -nt $SRC/big.bin ] \
	&& [ ! $CARD/vdl-tree/big.bin -ot $SRC/big.bin ]
step vdl-times $?
rm -f $CARD/vdl-times
$OPS $CARD verify
mark O 5000 | cmp -s - $CARD/vdl-touch-open
step vdl-touch-open $?
mark M 5000 | cmp -s - $CARD/vdl-chmod-open
step vdl-chmod-open $?
mark C 5000 | cmp -s - $CARD/vdl-touch-closed
step vdl-touch-closed $?
mark D 5000 | cmp -s - $CARD/vdl-chmod-closed
step vdl-chmod-closed $?
mark V 5000 | cmp -s - $CARD/vdl-mv-moved
step vdl-mv-open $?

$OPS $CARD
say "ops $?"
unmount $CARD
say "unmount $?"
sync
say done
