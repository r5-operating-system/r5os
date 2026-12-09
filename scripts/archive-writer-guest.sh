#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The Archive Kit's writer in QEMU (#5005).
# 1. distro/tests/archive/archive_writer_test: writes a tree (files, a
#    symlink, an empty folder, a 40 MB file, non-ASCII names) into every
#    format the kit can write, reads each back through BArchive and compares;
#    refuses ".." and a bare root; gathers data of unknown size; an
#    unfinished archive is removed.
# 2. ZipOMatic (Tracker's Compress): for each writable format, the folder is
#    compressed through the Format menu and Compress, the archive opens again
#    as a folder in Tracker and has the same files.
# Same harness as scripts/archive-formats-guest.sh:
#   TRTEST_GUEST=scripts/archive-writer-guest.sh \
#   TRTEST_EXTRA=/path/to/trcopy:/path/to/archive_writer_test \
#   scripts/qemu-tracker-cleanup.py IMAGE OUT
# Build the test on the host after a whole build (as
# scripts/build-stability-tests.sh builds its tests):
#   "$CXX" -O2 -Wall -o archive_writer_test -I"$WIN/distro/archive" \
#     "$WIN/distro/tests/archive/archive_writer_test.cpp" -L"$LIBS/kits" \
#     -L"$(dirname "$(find "$LIBS" -name libr5archive.so | head -1)")" \
#     -lbe -lr5archive

T=application/x-vnd.Be-TRAK
Z=application/x-vnd.haiku.zip-o-matic
zo=/boot/system/add-ons/Tracker/ZipOMatic
out=/boot/home/users/user/trtest-out
tc=/boot/home/users/user/trcopy
wt=/boot/home/users/user/archive_writer_test
z=/boot/home/users/user/aw
base=/boot/system/var/r5-archives
mkdir -p "$out"
chmod +x $tc $wt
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

# ---- 1. the writer, round trip ------------------------------------------
rm -rf $z; mkdir -p $z
$wt $z/kit > "$out/writer-test.txt" 2>&1
note "writer test exit $?: $(grep -E '^(FAIL|RESULT)' "$out/writer-test.txt" \
	| oneline)"

# ---- 2. Compress in Tracker, one format at a time -----------------------
mkdir -p $z/c/photos $z/c/empty
echo "R5 compress test" > $z/c/readme.txt
echo "a" > $z/c/photos/a.txt
chmod 755 $z/c/readme.txt
ln -s readme.txt $z/c/link-to-readme
echo "non-ASCII" > "$z/c/Ünïcödé €.txt"

# The format names and their first extension, as the add-ons list them.
for pair in zip:zip tar:tar tar.gz:tar.gz tar.bz2:tar.bz2 tar.xz:tar.xz \
		tar.zst:tar.zst 7z:7z; do
	f=${pair%%:*}; ext=${pair#*:}
	rm -f "$z/c.$ext"
	note "compress $f: $($tc launch $zo $z/c)"
	k=0
	while [ $k -lt 20 ] && ! hey $Z get Frame of Window 0 > /dev/null 2>&1
	do
		sleep 1; k=$((k + 1))
	done
	sleep 2
	note "$f menu: $(hey $Z 'frmt' Window 0 with format=$f 2>&1 \
		| oneline)"
	shot "zipomatic-$f"
	note "$f compress: $(hey $Z 'cmpr' Window 0 2>&1 | oneline)"
	k=0
	while [ $k -lt 60 ] && hey $Z get Frame of Window 0 > /dev/null 2>&1
	do
		sleep 1; k=$((k + 1))
	done
	note "$f: window closed after ${k} s, file: $(ls -l "$z/c.$ext" 2>&1)"
	note "$f type: $(catattr -d BEOS:TYPE "$z/c.$ext" 2>&1)"

	before=$(mounts)
	note "open c.$ext: $($tc openref "$z/c.$ext")"
	k=0
	while [ $k -lt 60 ] && [ "$(mounts)" = "$before" ]; do
		sleep 1; k=$((k + 1))
	done
	sleep 3
	mp=$(newest_mount)
	note "$f mounted after ${k} s: $(mounts) (want $((before + 1))) at $mp"
	note "$f same files: $(diff -r $z/c "$mp/c" 2>&1 && echo same)"
	note "$f modes: $(cd "$mp/c" 2>&1 && ls -l 2>&1 | oneline)"
	note "$f link: $(readlink "$mp/c/link-to-readme" 2>&1)"
	hey $T set Frame of Window "c.$ext" to "BRect(360,60,860,420)" \
		> /dev/null 2>&1
	shot "window-$f"
	hey $T quit Window "c.$ext" > /dev/null 2>&1
done

# ---- Stop leaves nothing behind -----------------------------------------
# Many files, so Stop comes between two of them.
mkdir -p $z/c/many
i=0
while [ $i -lt 400 ]; do
	dd if=/dev/urandom of=$z/c/many/f$i bs=1024 count=256 2> /dev/null
	i=$((i + 1))
done
rm -f $z/c.zip
note "stop: $($tc launch $zo $z/c)"
sleep 4
hey $Z 'frmt' Window 0 with format=zip > /dev/null 2>&1
hey $Z 'cmpr' Window 0 > /dev/null 2>&1
sleep 2
shot stop-running
# the Stop answer of the close question (ZIPPO_QUIT_OR_CONTINUE, button 0)
note "stop sent: $(hey $Z 'alrt' Window 0 with which=0 2>&1 | oneline)"
sleep 5
shot stop-done
note "after Stop: $(ls $z/c.zip 2>&1)"
note "end $(date)"
say done
