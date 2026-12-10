#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The Archive Kit's libarchive add-ons in QEMU (#4973 to #4976): tar,
# tar.gz, tar.bz2, tar.xz, tar.zst and 7z, made here with bsdtar, and a
# rar and a cab file when the host passes them, each open as a read-only
# folder in Tracker with the same files; a plain .gz (no tar inside) does
# not mount; the count line, the drop alert with the archive's name, and
# Settings, Archives with the formats in alphabetical order.
# Same harness as scripts/zipfolder-guest.sh:
#   TRTEST_GUEST=scripts/archive-formats-guest.sh \
#   TRTEST_EXTRA=/path/to/trcopy[:/path/to/test.rar][:/path/to/test.cab] \
#   scripts/qemu-tracker-cleanup.py IMAGE OUT

T=application/x-vnd.Be-TRAK
out=/boot/home/users/user/trtest-out
tc=/boot/home/users/user/trcopy
z=/boot/home/users/user/af
base=/boot/system/var/r5-archives
mkdir -p "$out"
chmod +x $tc
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
shot() { sleep 3; say "shot $1"; sleep 3; }
note() { echo "$*" >> "$out/notes.txt"; }
mounts() { df 2> /dev/null | grep -c archivefs; }
oneline() { tr '\n' ';'; }
newest_mount() {
	for d in $base/*; do
		[ "$(stat -c %d "$d" 2> /dev/null)" != "$(stat -c %d $base)" ] \
			&& last="$d"
	done
	echo "$last"
}

say start
n=0
while [ $n -lt 40 ] && ! hey application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date), id: $(id)"
note "installed: $(ls /boot/system/add-ons/ArchiveReaders 2>&1 | oneline)"
note "bsdtar: $(bsdtar --version 2>&1)"

# ---- the test tree ------------------------------------------------------
rm -rf $z; mkdir -p $z/src/photos $z/out
echo "R5 archive test" > $z/src/readme.txt
echo "a" > $z/src/photos/a.txt
dd if=/dev/urandom of=$z/src/photos/big.bin bs=1024 count=40000 2> /dev/null
ln -s readme.txt $z/src/link-to-readme
ln $z/src/readme.txt $z/src/hard-readme.txt 2> /dev/null

(cd $z/src && bsdtar -cf $z/t.tar . \
	&& bsdtar -czf $z/t.tar.gz . && bsdtar -cjf $z/t.tar.bz2 . \
	&& bsdtar -cJf $z/t.tar.xz . && bsdtar --zstd -cf $z/t.tar.zst . \
	&& bsdtar --format 7zip -cf $z/t.7z .)
cp $z/t.tar $z/noext && echo "plain gzip" | gzip > $z/plain.gz
for f in /boot/home/users/user/test.rar /boot/home/users/user/test.cab; do
	[ -f "$f" ] && cp "$f" $z/
done
mimeset -f $z
for f in $z/t.* $z/noext $z/plain.gz $z/test.rar $z/test.cab; do
	[ -f "$f" ] && note "type $(basename $f): $(catattr -d BEOS:TYPE $f 2>&1)"
done

# ---- each format opens as a folder --------------------------------------
for f in t.tar t.tar.gz t.tar.bz2 t.tar.xz t.tar.zst t.7z noext test.rar \
		test.cab; do
	[ -f $z/$f ] || { note "$f: not here"; continue; }
	before=$(mounts)
	note "open $f: $($tc openref $z/$f)"
	k=0
	while [ $k -lt 60 ] && [ "$(mounts)" = "$before" ]; do
		sleep 1; k=$((k + 1))
	done
	sleep 3
	mp=$(newest_mount)
	note "$f mounted after ${k} s: $(mounts) (want $((before + 1))) at $mp"
	note "$f list: $(cd $mp 2>&1 && ls -lR 2>&1 | oneline)"
	case $f in
		test.*) ;;
		*)	note "$f same files: $(diff -r $z/src $mp 2>&1 && echo same)"
			note "$f link: $(readlink $mp/link-to-readme 2>&1)" ;;
	esac
	note "$f write refused: $(touch $mp/new.txt 2>&1; echo rc=$?)"
	hey $T set Frame of Window $f to "BRect(360,60,860,420)" > /dev/null 2>&1
	shot "window-$f"
done

# ---- a drop into one is refused, with its name --------------------------
echo "dropped" > $z/drop.txt
open $z; sleep 6
note "select drop: $($tc select af $z/drop.txt)"
note "drop into t.tar.gz: $($tc copy af $(ls -d $base/* | head -1))"
sleep 5
shot drop-alert
say "key ret"; sleep 3

# ---- a plain .gz is not an archive: no mount, Expander opens -----------
before=$(mounts)
note "open plain.gz: $($tc openref $z/plain.gz)"
sleep 12
note "plain.gz: mounts $(mounts) (want $before)"
shot plain-gz

# ---- Settings, Archives -------------------------------------------------
/boot/system/preferences/Settings --page archives > /dev/null 2>&1 &
sleep 12
shot settings-archives
note "end $(date)"
say done
