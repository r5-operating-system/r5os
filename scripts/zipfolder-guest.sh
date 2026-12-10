#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Tracker 2027 step 6 in QEMU (docs/design/TRACKER-2027.md, section 3a): a
# zip opens as a read-only folder, a file is copied out, Extract all, a drop
# into the zip is refused, the volume stays while a file in it is open and
# goes when the window and the file are closed, and Settings, Archives.
# Also: someone else (uid 2001, through scripts/zipfolder-root.sh) can't
# list or read the mount, not by a path and not by an entry_ref; a crafted
# zip (evil.zip: "../", "/", links out, a size that lies) shows and unpacks
# nothing outside; and the mount goes when Tracker is killed.
#
# A QMP mouse drag does not reach Tracker as a drag, so copying out and the
# drop in use File > Copy to's own message through /boot/home/users/user/trcopy
# (scripts/trcopy.cpp); a drop runs the same BPoseView::MoveSelectionInto().
# The zips come from scripts/make-zipfolder-test.py.
#   TRTEST_GUEST=scripts/zipfolder-guest.sh \
#   TRTEST_EXTRA=/path/to/trcopy:/path/to/test.zip:/path/to/evil.zip \
#   TRTEST_ROOT=scripts/zipfolder-root.sh \
#   scripts/qemu-tracker-cleanup.py IMAGE OUT

T=application/x-vnd.Be-TRAK
out=/boot/home/users/user/trtest-out
tc=/boot/home/users/user/trcopy
z=/boot/home/users/user/zt
base=/boot/system/var/r5-archives
mkdir -p "$out"
chmod +x $tc
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
shot() { sleep 3; say "shot $1"; sleep 3; }
note() { echo "$*" >> "$out/notes.txt"; }
mounts() { df 2> /dev/null | grep -c archivefs; }
oneline() { tr '\n' ';'; }
windows() {
	n=$(timeout 10 hey $T count Window 2> /dev/null | sed -n 's/.*"result".*: \([0-9]*\).*/\1/p')
	i=0
	while [ $i -lt "${n:-0}" ]; do
		timeout 5 hey $T get Title of Window $i 2> /dev/null \
			| sed -n 's/.*"result".*: "\(.*\)"$/\1/p'
		i=$((i + 1))
	done | tr '\n' '|'
}
# the mount point that is not $1
other_mount() {
	for d in $base/*; do
		[ "$d" != "$1" ] && [ "$(stat -c %d "$d" 2> /dev/null)" != "$(stat -c %d $base)" ] \
			&& { echo "$d"; return; }
	done
}

say start
n=0
while [ $n -lt 40 ] && ! hey application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date), id: $(id)"
note "installed: $(ls /boot/system/lib/libr5archive.so \
	/boot/system/add-ons/ArchiveReaders/ZipArchive \
	/boot/system/add-ons/userlandfs/archivefs 2>&1 | oneline)"

mkdir -p $z/out
cp /boot/home/users/user/test.zip $z/test.zip
mimeset -f $z/test.zip
note "type: $(catattr -d BEOS:TYPE $z/test.zip 2>&1)"
echo "dropped" > $z/drop.txt
open $z; sleep 8
hey $T set Frame of Window zt to "BRect(30,60,330,330)" > /dev/null 2>&1
sleep 2

# ---- double-click: Enter on the selected zip runs the same OpenRef() ----
note "select zip: $($tc select zt $z/test.zip)"
say "key ret"
k=0
while [ $k -lt 30 ] && [ "$(mounts)" = 0 ]; do sleep 1; k=$((k + 1)); done
sleep 5
note "mounted after ${k} s: $(mounts) (want 1)"
note "df: $(df 2> /dev/null | grep archivefs)"
mp=$(other_mount none)
note "mount point: $mp; $(ls -ld $mp 2>&1)"
note "windows: $(windows)"
hey $T set Frame of Window test.zip to "BRect(360,60,860,420)" > /dev/null 2>&1
note "list: $(cd $mp && ls -lR 2>&1 | oneline)"
note "readme: $(head -1 $mp/readme.txt 2>&1)"
note "write refused: $(touch $mp/new.txt 2>&1; echo rc=$?)"
note "desktop icon (want 0): $(hey $T get Entry of Poses of Window Desktop 2> /dev/null | grep -c r5-archives)"
shot zip-window

# ---- someone else -------------------------------------------------------
dev=$(stat -c %d $mp/readme.txt)
rm -f /tmp/zt-res
echo "$mp $dev $(stat -c %i $mp) $(stat -c %i $mp/photos)" > /tmp/zt-req.tmp
chmod 644 /tmp/zt-req.tmp
mv /tmp/zt-req.tmp /tmp/zt-req
k=0
while [ $k -lt 30 ] && [ ! -f /tmp/zt-res ]; do sleep 1; k=$((k + 1)); done
note "$(cat /tmp/zt-res 2>&1)"
note "mine readref folder (want No error): $($tc readref $dev $(stat -c %i $mp/photos) a.txt)"

# ---- copy a file out (the code a drag out runs) -------------------------
note "select readme: $($tc select test.zip $mp/readme.txt)"
note "copy out: $($tc copy test.zip $z/out)"
sleep 6
note "copied out: $(cmp $mp/readme.txt $z/out/readme.txt 2>&1 && echo same)"

# ---- a drop into the zip is refused -------------------------------------
note "select drop: $($tc select zt $z/drop.txt)"
note "drop in: $($tc copy zt $mp)"
sleep 5
note "windows after drop: $(windows)"
shot zip-refused
note "nothing written: $(ls $mp/drop.txt 2>&1)"
say "key ret"; sleep 3

# ---- File > Extract all… -----------------------------------------------
note "extract: $($tc extract test.zip)"
sleep 6
note "windows with panel: $(windows)"
shot extract-panel
say "key ret"
k=0
while [ $k -lt 40 ] && [ ! -f $z/test/photos/b.txt ]; do
	sleep 1; k=$((k + 1))
done
sleep 4
note "extracted after ${k} s: $(cd $z/test 2>&1 && ls -lR 2>&1 | oneline)"
note "diff against the zip: $(diff -r $mp $z/test 2>&1 && echo same)"
note "link: $(readlink $z/test/link-to-readme 2>&1)"
shot extract-done

# ---- a crafted zip ------------------------------------------------------
cp /boot/home/users/user/evil.zip $z/evil.zip
mimeset -f $z/evil.zip
note "open evil: $($tc openref $z/evil.zip)"
k=0
while [ $k -lt 30 ] && [ "$(mounts)" != 2 ]; do sleep 1; k=$((k + 1)); done
sleep 4
emp=$(other_mount $mp)
note "evil mounted: $(mounts) at $emp"
note "evil list (want ok.txt, fine-link, out/ with x.txt, bomb.bin): $(cd $emp && ls -lR 2>&1 | oneline)"
note "evil bomb: $(cat $emp/bomb.bin 2> /dev/null | wc -c) bytes; $(cat $emp/bomb.bin > /dev/null 2>&1; echo rc=$?)"
hey $T set Frame of Window evil.zip to "BRect(360,60,860,420)" > /dev/null 2>&1
shot evil-window
note "extract evil: $($tc extract evil.zip)"
sleep 6
note "windows with panel: $(windows)"
shot evil-extract-panel
say "key ret"
k=0
while [ $k -lt 30 ] && [ ! -f $z/evil/ok.txt ]; do sleep 1; k=$((k + 1)); done
sleep 4
note "evil extracted: $(cd $z/evil 2>&1 && ls -lR 2>&1 | oneline)"
note "nothing outside (want none): $(ls -d $z/escape.txt $z/up.txt /boot/home/users/user/escape.txt /boot/home/users/user/up.txt /abs.txt /boot/abs.txt $z/x.txt 2> /dev/null | oneline)"
# bomb.bin cannot be read: the copy asks what to do; answer with the
# default button, so the copy ends and lets go of the zip.
shot evil-extracted
say "key ret"; sleep 4
shot evil-answered
hey $T quit Window evil.zip > /dev/null 2>&1
sleep 2

# ---- unmount after the last window and the last open file ---------------
# a reader that keeps a file in the zip open for 25 seconds
[ -f "$mp/photos/a.txt" ] && { sleep 25 < "$mp/photos/a.txt"; } &
reader=$!
sleep 1
hey $T quit Window test.zip > /dev/null 2>&1
sleep 10
note "window closed, file open: mounts $(mounts) (want 1: evil gone, test kept)"
wait $reader
k=0
while [ $k -lt 30 ] && [ "$(mounts)" != 0 ]; do sleep 1; k=$((k + 1)); done
note "file closed: mounts $(mounts) after ${k} s (want 0); left: $(ls $base 2>&1 | oneline)"

# ---- Tracker killed: the mount goes -------------------------------------
note "open again: $($tc openref $z/test.zip)"
k=0
while [ $k -lt 30 ] && [ "$(mounts)" = 0 ]; do sleep 1; k=$((k + 1)); done
sleep 4
tid=$(ps | grep '/Tracker' | grep -v grep | tr -s ' ' | sed 's/^ //' | cut -d' ' -f2 | head -1)
note "before kill: mounts $(mounts), Tracker team $tid"
kill -9 "$tid" 2> /dev/null
k=0
while [ $k -lt 30 ] && [ "$(mounts)" != 0 ]; do sleep 1; k=$((k + 1)); done
note "Tracker killed: mounts $(mounts) after ${k} s (want 0); left: $(ls $base 2>&1 | oneline)"
sleep 10

# ---- Settings, Archives --------------------------------------------------
/boot/system/preferences/Settings --page archives > /dev/null 2>&1 &
sleep 12
shot settings-archives
note "settings file: $(ls -l /boot/home/users/user/config/settings/r5/archives 2>&1)"
note "end $(date)"
say done
