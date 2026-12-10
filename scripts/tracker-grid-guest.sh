#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Icons on a grid in Tracker (#4877) and the Quick Preview window in QEMU, the
# guest side. A dropped icon goes to the nearest free grid spot, "Arrange
# automatically" keeps the icons in order, the grid follows the icon size,
# the menu items, the Settings page and the preview window. Then the file
# operations of review #4931: undo after Skip, merged folders with "for all",
# two folders with the same name in Trash, a Replace that fails because the
# disk is full, and renaming many files at once. Then review #4935: Keep
# both and a merge on another disk with undo, Trash from two disks, a link
# and a case-only rename on FAT, and a drop of 500 icons.
#   TRTEST_GUEST=scripts/tracker-grid-guest.sh \
#   TRTEST_EXTRA=/path/to/trcopy scripts/qemu-tracker-cleanup.py IMAGE OUT

T=application/x-vnd.Be-TRAK
out=/boot/home/users/user/trtest-out
tc=/boot/home/users/user/trcopy
d=/boot/home/users/user/gt
mkdir -p "$out"
chmod +x $tc
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
shot() { sleep 3; say "shot $1"; sleep 3; }
note() { echo "$*" >> "$out/notes.txt"; }
alive() {
	if hey $T get Window 0 > /dev/null 2>&1; then echo alive; else echo gone; fi
}
asking() {
	# wait up to 20 s for the conflict window
	k=0
	while [ $k -lt 20 ]; do
		[ "$($tc asking)" = 1 ] && { echo yes; return; }
		sleep 1; k=$((k + 1))
	done
	echo no
}
settle() {
	k=0
	while [ $k -lt 20 ] && [ "$($tc asking)" = 1 ]; do sleep 1; k=$((k + 1)); done
	sleep 4
}
show() { echo "$1: $(cat "$1" 2>&1)"; }
typeword() {
	for c in $(echo "$1" | sed 's/./& /g'); do say "key $c"; sleep 0.3; done
}
# disk <name>: the test disk made by scripts/tracker-grid-root.sh (as root,
# before Sign in; the FAT disk after Sign in, for the person signed in) is
# mounted at /boot/home/users/user/mnt/<name>
disk() {
	k=0
	while [ $k -lt 120 ] && ! grep -q "^$1 " /boot/home/users/user/mnt/ready 2> /dev/null; do
		sleep 1; k=$((k + 1))
	done
	grep -q "^$1 ok" /boot/home/users/user/mnt/ready 2> /dev/null
}
diskstate() {
	disk "$1"
	[ -f /boot/home/users/user/mnt/ready ] || { echo "no ready file"; return; }
	grep "^$1" /boot/home/users/user/mnt/ready | tr '\n' ' '
}
grid() {
	hey $T R5gs 2> /dev/null | grep -i "AlignToGrid\|AutoArrange" \
		| tr -s ' \n' ' '
}

say start
n=0
while [ $n -lt 40 ] && ! hey application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"
note "settings at start: $(grid)"

mkdir -p $d/c-folder
printf 'Grid\n' > $d/a-notes.txt
screenshot -s $d/b-picture.png > /dev/null 2>&1
[ -f $d/b-picture.png ] || screenshot $d/b-picture.png > /dev/null 2>&1
[ -f $d/b-picture.png ] || cp "$(find /boot/system/data -name '*.png' 2> /dev/null | head -1)" $d/b-picture.png
note "picture: $(ls -l $d/b-picture.png 2>&1 | tr -s ' ' | cut -d' ' -f5,9)"
dd if=/dev/urandom of=$d/d-blob bs=1024 count=8 2> /dev/null
echo e > $d/e-text.txt

open $d; sleep 8
hey $T set Frame of Window gt to "BRect(84, 48, 700, 460)" > /dev/null 2>&1
sleep 3
say "keys alt 1"; sleep 4           # icon view
L=84; P=110                         # the pose view starts below the navigator
shot grid-start
note "after icon view: tracker $(alive)"

# ---- a drop lands on the nearest grid spot -----------------------------------
# the second icon (around x 120), dropped off the grid, lower right
# (icons are grabbed at their upper left, away from the preview button)
say "drag $((L + 110)) $((P + 16)) $((L + 147)) $((P + 133))"; sleep 4
shot grid-drop-snaps
# the third icon dropped next to the first one (a folder), on its grid spot
# but not on the folder itself, which would move it into the folder: it
# takes the nearest free spot
say "drag $((L + 206)) $((P + 16)) $((L + 56)) $((P + 40))"; sleep 4
shot grid-drop-occupied
note "after drops: tracker $(alive); in gt $(ls $d | tr '\n' '|') (want b-picture.png still there)"

# ---- the menu items ----------------------------------------------------------
say "rclick $((L + 450)) $((P + 300))"; sleep 3
shot grid-window-menu
say "key esc"; sleep 2
say "rclick 640 700"; sleep 3
shot grid-desktop-menu
say "key esc"; sleep 2

# ---- the grid follows the icon size ------------------------------------------
say "keys alt kp_add"; sleep 3
say "keys alt kp_add"; sleep 4
shot grid-larger
say "keys alt minus"; sleep 3
say "keys alt minus"; sleep 4
shot grid-back
note "after icon size: tracker $(alive)"

# ---- arrange automatically ---------------------------------------------------
hey -s $T R5gs with "AutoArrange=bool(true)" > /dev/null 2>&1; sleep 4
note "after AutoArrange on: $(grid)"
shot grid-arranged
touch $d/aa-new; sleep 4
shot grid-arranged-new
rm -f $d/d-blob; sleep 4
shot grid-arranged-removed
note "after arrange: tracker $(alive)"
hey -s $T R5gs with "AutoArrange=bool(false)" > /dev/null 2>&1; sleep 2
note "after AutoArrange off: $(grid)"

# ---- the Settings page and Tracker's preferences -----------------------------
/boot/system/preferences/Settings --page deskbar > /dev/null 2>&1 &
sleep 8
# it must fit 1030 x 610 at font 12 without a scroll bar
note "settings frame: $(hey application/x-vnd.R5OS-Settings get Frame of Window 0 2>&1 | tr -s ' \n' ' ')"
shot grid-settings-page
hey -s application/x-vnd.R5OS-Settings quit > /dev/null 2>&1; sleep 2

# ---- Quick Preview: the window next to the Tracker window ---------------------
QP=application/x-vnd.R5-QuickPreview
note "quick preview before: $(hey $QP get Window 0 > /dev/null 2>&1 && echo open || echo none)"
hey -s $QP quit > /dev/null 2>&1; sleep 2
hey $T set Active of Window gt to true > /dev/null 2>&1; sleep 1
note "select: $($tc select gt $d/b-picture.png)"
say "key spc"; sleep 6
shot qp-picture
say "key right"; sleep 5
shot qp-next
say "key esc"; sleep 1
# closed and opened again at once: a new window, no crash (#4921 review)
say "key spc"; sleep 6
shot qp-reopened
note "quick preview after close and reopen: $(if hey -s application/x-vnd.R5-QuickPreview get Window 0 > /dev/null 2>&1; then echo window; else echo none; fi)"
say "key esc"; sleep 3
# a text file: its text is in the window (#4935, Q3)
hey $T set Active of Window gt to true > /dev/null 2>&1; sleep 1
note "select text: $($tc select gt $d/a-notes.txt)"
say "key spc"; sleep 6
shot qp-text
note "quick preview title: $(hey $QP get Title of Window 0 2>&1 | tr -s ' \n' ' ' | cut -c1-200) (want a-notes.txt; the text is in the shot qp-text)"
note "quick preview active: $(hey $QP get Active of Window 0 2>&1 | tr -s ' \n' ' ' | cut -c1-120)"
hey -s $QP quit > /dev/null 2>&1; sleep 3
note "quick preview after quit: $(hey $QP get Window 0 > /dev/null 2>&1 && echo open || echo none)"

# ---- the preview button (owner, 6 Dec 2026) ----------------------------------
# aa-new is an empty file without a type, third in the first row. A click on
# its preview button opens Quick Preview with "Open with..." (no application of
# its own); a drag from the button moves the icon and opens nothing.
hey $T set Active of Window gt to true > /dev/null 2>&1; sleep 1
note "preview button: aa-new type '$(catattr -d BEOS:TYPE $d/aa-new 2> /dev/null)'"
say "move $((L + 200)) $((P + 28))"; sleep 2
say "move $((L + 222)) $((P + 34))"; sleep 2
shot qp-button-hover
say "click $((L + 222)) $((P + 34))"; sleep 6
shot qp-untyped
note "preview button click: $(hey $QP get Title of Window 0 2>&1 | tr -s ' \n' ' ' | cut -c1-120) (want aa-new; the button says Open with... in the shot qp-untyped)"
hey -s $QP quit > /dev/null 2>&1; sleep 3
hey $T set Active of Window gt to true > /dev/null 2>&1; sleep 1
say "move $((L + 200)) $((P + 28))"; sleep 2
say "drag $((L + 222)) $((P + 34)) $((L + 230)) $((P + 260))"; sleep 5
shot qp-button-drag
note "preview button drag: quick preview $(hey $QP get Window 0 > /dev/null 2>&1 && echo open || echo none) (want none); aa-new $(ls $d/aa-new > /dev/null 2>&1 && echo 'still in gt' || echo gone)"

# ---- Align to grid: how long it takes (review of #4877) ----------------------
dk=$(finddir B_DESKTOP_DIRECTORY 2> /dev/null)
i=1
while [ $i -le 60 ]; do touch "$dk/grid-$i"; i=$((i + 1)); done
mkdir -p /boot/home/users/user/g2k
i=1
while [ $i -le 2000 ]; do touch /boot/home/users/user/g2k/f$i; i=$((i + 1)); done
sleep 6
hey -s $T R5gs with "AlignToGrid=bool(false)" > /dev/null 2>&1; sleep 2
note "align Desktop 60 icons, on the grid: $($tc aligntime Desktop)"
open /boot/home/users/user/g2k; sleep 12
hey $T set Frame of Window g2k to "BRect(84, 48, 900, 700)" > /dev/null 2>&1
sleep 3
say "keys alt 1"; sleep 8
hey -s $T R5gs with "AlignToGrid=bool(false)" > /dev/null 2>&1; sleep 2
note "align g2k 2000 icons, on the grid: $($tc aligntime g2k)"
# every icon off the grid: all selected, dragged by a part of a grid step
hey -s $T R5gs with "AlignToGrid=bool(false)" > /dev/null 2>&1; sleep 2
say "click 500 600"; sleep 1
say "keys alt a"; sleep 3
say "drag $((L + 20)) $((P + 22)) $((L + 39)) $((P + 35))"; sleep 10
shot grid-2000-offgrid
note "align g2k 2000 icons, all off the grid: $($tc aligntime g2k)"
shot grid-2000-aligned
hey $T quit Window g2k > /dev/null 2>&1; sleep 2
rm -f "$dk"/grid-*
rm -rf /boot/home/users/user/g2k
note "after timing: $(grid)"

note "tracker: $(if hey $T get Window 0 > /dev/null 2>&1; then echo alive; else echo gone; fi)"
note "settings at end: $(grid)"

# ==== file operations, review #4931 ==========================================
s=/boot/home/users/user/fos
mkdir -p $s/box
echo new > $s/a.txt; echo new > $s/b.txt; echo new > $s/c.txt
echo new > $s/d.txt
echo new > $s/box/n.txt
mkdir -p /boot/home/users/user/fu1 /boot/home/users/user/fu2/box
echo old > /boot/home/users/user/fu1/a.txt
echo old > /boot/home/users/user/fu2/c.txt; echo old > /boot/home/users/user/fu2/d.txt
echo old > /boot/home/users/user/fu2/box/n.txt
open $s; sleep 6

# ---- D1: undo after Skip never touches the file that was already there ------
note "D1 copy: $($tc select fos $s/a.txt $s/b.txt) $($tc copy fos /boot/home/users/user/fu1)"
note "D1 asks: $(asking)"
shot fo-conflict-question
note "$($tc answer 1)"; settle
note "D1 before undo: $(ls /boot/home/users/user/fu1 | tr '\n' ' ') (want a.txt b.txt)"
note "$($tc undo fos)"; sleep 5
note "D1 $(show /boot/home/users/user/fu1/a.txt) (want old)"
note "D1 after undo: $(ls /boot/home/users/user/fu1 | tr '\n' ' ') (want a.txt only)"
trash=$(finddir B_TRASH_DIRECTORY 2> /dev/null)
note "D1 trash: $(ls "$trash" | tr '\n' '|') (want b.txt there)"

# ---- A2: "for all" at the top does not reach a merged folder ----------------
note "A2 copy: $($tc select fos $s/c.txt $s/d.txt $s/box) $($tc copy fos /boot/home/users/user/fu2)"
note "A2 asks: $(asking)"
shot fo-forall-question
note "$($tc answer 3 all)"; sleep 4
note "A2 asks inside the merged folder: $(asking) (want yes)"
shot fo-merged-question
note "$($tc answer 1)"; settle
note "A2 $(show /boot/home/users/user/fu2/c.txt) (want new)"
note "A2 $(show /boot/home/users/user/fu2/d.txt) (want new, from the for-all answer)"
note "A2 $(show /boot/home/users/user/fu2/box/n.txt) (want old)"
note "A2 undo: $($tc undo fos)"; sleep 5
note "A2 merged folder after undo: $(ls /boot/home/users/user/fu2/box | tr '\n' ' ') (want n.txt)"
hey $T quit Window fos > /dev/null 2>&1; sleep 2

# ---- A3: two folders with the same name go to Trash, none is merged ---------
mkdir -p /boot/home/users/user/ft1/Photos /boot/home/users/user/ft2/Photos
echo first > /boot/home/users/user/ft1/Photos/p.txt
echo second > /boot/home/users/user/ft2/Photos/p.txt
open /boot/home/users/user/ft1; sleep 5
note "A3 first: $($tc select ft1 /boot/home/users/user/ft1/Photos) $($tc trash ft1)"
sleep 5
open /boot/home/users/user/ft2; sleep 5
note "A3 second: $($tc select ft2 /boot/home/users/user/ft2/Photos) $($tc trash ft2)"
sleep 6
note "A3 asks: $($tc asking) (want 0)"
for f in "$trash"/Photos*; do note "A3 $(show "$f/p.txt")"; done
note "A3 want: Photos/p.txt first, Photos copy/p.txt second"
hey $T quit Window ft1 > /dev/null 2>&1
hey $T quit Window ft2 > /dev/null 2>&1; sleep 2

# ---- B2: a Replace that fails (disk full) keeps the old file ----------------
note "B2 disk: $(diskstate small)"
if disk small; then
	echo old > /boot/home/users/user/mnt/small/keep.txt
	dd if=/dev/zero of=/boot/home/users/user/mnt/small/gap bs=1024 count=600 2> /dev/null
	dd if=/dev/zero of=/boot/home/users/user/mnt/small/fill bs=65536 2> /dev/null
	rm -f /boot/home/users/user/mnt/small/gap; sync
	mkdir -p /boot/home/users/user/fb
	dd if=/dev/urandom of=/boot/home/users/user/fb/keep.txt bs=1024 count=100 2> /dev/null
	dd if=/dev/urandom of=/boot/home/users/user/attr.bin bs=1024 count=1024 2> /dev/null
	addattr -t raw -f /boot/home/users/user/attr.bin r5:big /boot/home/users/user/fb/keep.txt
	open /boot/home/users/user/fb; sleep 5
	note "B2 copy: $($tc select fb /boot/home/users/user/fb/keep.txt) $($tc copy fb /boot/home/users/user/mnt/small)"
	note "B2 asks: $(asking)"
	note "$($tc answer 3)"; sleep 8
	shot fo-replace-failed
	# one alert; a second Enter would open the selected file
	say "key ret"; sleep 3
	say "key esc"; sleep 2
	settle
	note "B2 $(show /boot/home/users/user/mnt/small/keep.txt) (want old)"
	note "B2 left over: $(ls -a /boot/home/users/user/mnt/small | grep r5-replace | tr '\n' ' ') (want nothing)"
	hey $T quit Window fb > /dev/null 2>&1
else
	note "B2 not run: no small disk"
fi
note "B2 Shared rights: not run, the guest script runs as the administrator"

# ---- A4, A8: renaming many files at once ------------------------------------
r=/boot/home/users/user/ren
mkdir -p $r
for i in 1 2 3; do echo $i > $r/photo$i.jpg; done
echo taken > "$r/trip 2.jpg"
open $r; sleep 6
hey $T set Frame of Window ren to "BRect(84, 48, 700, 460)" > /dev/null 2>&1
hey $T set Active of Window ren to true > /dev/null 2>&1; sleep 1
note "A4 select: $($tc select ren $r/photo1.jpg $r/photo2.jpg $r/photo3.jpg)"
sleep 2
say "key f2"; sleep 3
typeword trip; sleep 2
shot fo-rename-hint
say "rclick 900 650"; sleep 3
# twice: under load the menu can open after the first Escape
say "key esc"; sleep 3
say "key esc"; sleep 2
note "A4 after leaving the field: $(ls $r | tr '\n' '|') (want photo1-3 unchanged)"
hey $T set Active of Window ren to true > /dev/null 2>&1; sleep 1
note "A8 select: $($tc select ren $r/photo1.jpg $r/photo2.jpg $r/photo3.jpg)"
say "click 300 200"; sleep 1
note "A8 select again: $($tc select ren $r/photo1.jpg $r/photo2.jpg $r/photo3.jpg)"
say "key f2"; sleep 3
typeword trip; sleep 2
shot fo-rename-hint-taken
say "key ret"; sleep 4
note "A8 after Enter: $(ls $r | tr '\n' '|') (want trip 1, trip 3, trip 4 and the taken trip 2)"
note "A6 undo: $($tc undo ren)"; sleep 4
note "A6 after undo: $(ls $r | tr '\n' '|') (want photo1-3 and trip 2)"
hey $T quit Window ren > /dev/null 2>&1

# ---- D2, A1: undo of a move puts things back under their own names ----------
m=/boot/home/users/user/fm
mkdir -p $m/src/m $m/dst/m
echo src > $m/src/x.txt; echo dst > $m/dst/x.txt
echo inner > $m/src/m/inner.txt; echo other > $m/dst/m/other.txt
open $m/src; sleep 5
note "D2 move: $($tc select src $m/src/x.txt) $($tc move src $m/dst)"
note "D2 asks: $(asking)"
note "$($tc answer 2)"; settle
note "D2 before undo: $(ls $m/dst | tr '\n' '|') (want x.txt copy next to x.txt)"
note "D2 undo: $($tc undo src)"; sleep 6
note "D2 $(show $m/src/x.txt) (want src) $(show $m/dst/x.txt) (want dst)"
note "A1 move: $($tc select src $m/src/m) $($tc move src $m/dst)"; settle
note "A1 before undo: src $(ls $m/src | tr '\n' '|') dst/m $(ls $m/dst/m | tr '\n' '|')"
note "A1 undo: $($tc undo src)"; sleep 6
note "A1 after undo: $(show $m/src/m/inner.txt) (want inner); dst/m $(ls $m/dst/m | tr '\n' '|') (want other.txt only)"
hey $T quit Window src > /dev/null 2>&1; sleep 2
# ==== review of #4934 (#4935): other disks, links on FAT, a large drop =======
note "second disk: $(diskstate vol2)"
if disk vol2; then
	# ---- F1, F4: Keep both on a move to another disk, then undo ----------
	v=/boot/home/users/user/fv
	mkdir -p $v/src/k /boot/home/users/user/mnt/vol2/dst/k
	echo src > $v/src/y.txt; echo dst > /boot/home/users/user/mnt/vol2/dst/y.txt
	echo inner > $v/src/k/inner.txt; echo other > /boot/home/users/user/mnt/vol2/dst/k/other.txt
	open $v/src; sleep 5
	note "F1 move: $($tc select src $v/src/y.txt) $($tc move src /boot/home/users/user/mnt/vol2/dst)"
	note "F1 asks: $(asking)"
	note "$($tc answer 2)"; settle
	note "F1 before undo: $(ls /boot/home/users/user/mnt/vol2/dst | tr '\n' '|') (want y.txt copy next to y.txt)"
	note "F1 undo: $($tc undo src)"; sleep 8
	note "F1 $(show $v/src/y.txt) (want src) $(show /boot/home/users/user/mnt/vol2/dst/y.txt) (want dst)"
	note "F1 after undo: $(ls /boot/home/users/user/mnt/vol2/dst | tr '\n' '|') (want k and y.txt, no y.txt copy)"
	# ---- F2, F4: a merge into an existing folder on another disk, then undo
	note "F2 move: $($tc select src $v/src/k) $($tc move src /boot/home/users/user/mnt/vol2/dst)"
	note "F2 asks: $(asking)"; settle
	note "F2 before undo: src $(ls $v/src | tr '\n' '|') dst/k $(ls /boot/home/users/user/mnt/vol2/dst/k | tr '\n' '|') (want inner.txt and other.txt)"
	note "F2 undo: $($tc undo src)"; sleep 8
	note "F2 after undo: $(show $v/src/k/inner.txt) (want inner); dst/k $(ls /boot/home/users/user/mnt/vol2/dst/k | tr '\n' '|') (want other.txt only)"
	note "F2 left over: $(ls -a $v/src /boot/home/users/user/mnt/vol2/dst | grep r5-undo | tr '\n' ' ') (want nothing)"
	hey $T quit Window src > /dev/null 2>&1; sleep 2

	# ---- F3: Trash from two disks in one go, then undo ---------------------
	# Tracker shows only the boot disk's Desktop; a query window shows files
	# from every disk, so one selection holds a file from each.
	echo boot > "$dk/tz1.txt"
	echo decoy > "$trash/tz2.txt"
	q=/boot/home/users/user/f3q
	rm -f $q; touch $q
	addattr -t mime BEOS:TYPE application/x-vnd.Be-query $q
	addattr _trk/qrystr '(name=="tz?.txt")' $q
	sleep 4
	open $q; sleep 10
	shot fo-two-disks-query
	note "F3 trash: $($tc select f3q "$dk/tz1.txt" /boot/home/users/user/mnt/vol2/home/Desktop/tz2.txt) $($tc trash f3q)"
	sleep 6
	note "F3 after trash: boot Desktop $(ls "$dk" | grep tz | tr '\n' ' ')(want none); vol2 Desktop $(ls /boot/home/users/user/mnt/vol2/home/Desktop | grep tz | tr '\n' ' ')(want none); vol2 Trash $(finddir -v /boot/home/users/user/mnt/vol2 B_TRASH_DIRECTORY 2>&1) $(ls "$(finddir -v /boot/home/users/user/mnt/vol2 B_TRASH_DIRECTORY 2> /dev/null)" 2> /dev/null | tr '\n' ' ')(want tz2.txt); boot Trash $(ls "$trash" | grep tz | tr '\n' ' ')(want tz1.txt and the decoy tz2.txt, no tz2.txt copy)"
	note "F3 undo: $($tc undo f3q)"; sleep 8
	note "F3 $(show "$dk/tz1.txt") (want boot) $(show /boot/home/users/user/mnt/vol2/home/Desktop/tz2.txt) (want vol2)"
	note "F3 $(show "$trash/tz2.txt") (want decoy, still in the boot Trash)"
	hey $T quit Window f3q > /dev/null 2>&1; sleep 2
	rm -f $q
	rm -f "$dk/tz1.txt" "$trash/tz2.txt"
else
	note "F1-F4 not run: no second disk"
fi

note "FAT disk: $(diskstate fat)"
fatwrite=no
disk fat && touch /boot/home/users/user/mnt/fat/probe.tmp 2> /dev/null && fatwrite=yes
rm -f /boot/home/users/user/mnt/fat/probe.tmp
note "FAT disk writable for the signed-in account: $fatwrite (uid $(id -u), disk $(ls -ld /boot/home/users/user/mnt/fat | awk '{print $1, $3}'))"
if [ $fatwrite = yes ]; then
	# ---- O1: a link that replaces a file on FAT keeps the file -------------
	mkdir -p /boot/home/users/user/fl
	echo old > /boot/home/users/user/mnt/fat/lk.txt; echo new > /boot/home/users/user/fl/lk.txt
	open /boot/home/users/user/fl; sleep 5
	# a busy Tracker may answer later than trcopy waits: one more try
	sel=$($tc select fl /boot/home/users/user/fl/lk.txt)
	case "$sel" in *"No error"*) ;; *) sleep 5; sel="$sel, again: $($tc select fl /boot/home/users/user/fl/lk.txt)";; esac
	note "O1 link: $sel $($tc link fl /boot/home/users/user/mnt/fat)"
	note "O1 asks: $(asking)"
	note "$($tc answer 3)"; sleep 6
	shot fo-link-on-fat
	say "key ret"; sleep 3
	settle
	note "O1 $(show /boot/home/users/user/mnt/fat/lk.txt) (want old)"
	note "O1 left over: $(ls -a /boot/home/users/user/mnt/fat | grep r5-link | tr '\n' ' ') (want nothing)"
	hey $T quit Window fl > /dev/null 2>&1; sleep 2

	# ---- O4: rename many where only the case changes, on FAT ---------------
	mkdir -p /boot/home/users/user/mnt/fat/rn
	echo 1 > "/boot/home/users/user/mnt/fat/rn/Trip 1.jpg"; echo 2 > "/boot/home/users/user/mnt/fat/rn/Trip 2.jpg"
	open /boot/home/users/user/mnt/fat/rn; sleep 5
	hey $T set Frame of Window rn to "BRect(84, 48, 700, 460)" > /dev/null 2>&1
	note "O4 select: $($tc select rn "/boot/home/users/user/mnt/fat/rn/Trip 1.jpg" "/boot/home/users/user/mnt/fat/rn/Trip 2.jpg")"
	sleep 2
	say "key f2"; sleep 3
	typeword trip; sleep 2
	say "key ret"; sleep 4
	note "O4 after Enter: $(ls /boot/home/users/user/mnt/fat/rn | tr '\n' '|') (want trip 1.jpg and trip 2.jpg)"
	shot fo-rename-on-fat
	# a "could not be renamed" alert holds the window: Escape closes it
	say "key esc"; sleep 2
	note "O4 syslog: $(grep 'Tracker: could not rename' /var/log/syslog 2> /dev/null | tail -3 | tr '\n' '|')"
	hey $T quit Window rn > /dev/null 2>&1; sleep 2
else
	note "O1, O4 not run: the FAT disk is not writable for the signed-in account"
fi

# ---- H1: a hard link on the boot disk: renaming "a" onto its other name "b"
# must not report success while nothing changed --------------------------------
h=/boot/home/users/user/hl
mkdir -p $h
echo a > $h/a
note "H1 ln: $(ln $h/a $h/b 2>&1; echo "rc $?")"
note "H1 before: $(ls -i $h 2>&1 | tr -s ' \n' ' ')"
open $h; sleep 5
hey $T set Frame of Window hl to "BRect(84, 48, 700, 460)" > /dev/null 2>&1
hey $T set Active of Window hl to true > /dev/null 2>&1; sleep 1
note "H1 select: $($tc select hl $h/a)"
sleep 2
say "key f2"; sleep 3
say "keys alt a"; sleep 1
typeword b; sleep 1
say "key ret"; sleep 4
shot fo-hardlink-rename
note "H1 after: $(ls -i $h 2>&1 | tr -s ' \n' ' ') a: $(cat $h/a 2>&1) b: $(cat $h/b 2>&1) (want a and b both still there, or a clear error)"
say "key esc"; sleep 2
say "key esc"; sleep 2
note "H1 syslog: $(grep 'Tracker: could not rename' /var/log/syslog 2> /dev/null | tail -2 | tr '\n' '|')"
hey $T quit Window hl > /dev/null 2>&1; sleep 2
rm -rf $h

# ---- G3: a drop of 500 icons into another window, Align to grid on ----------
mkdir -p /boot/home/users/user/g500 /boot/home/users/user/g500d
i=1
while [ $i -le 500 ]; do touch /boot/home/users/user/g500/f$i; i=$((i + 1)); done
hey -s $T R5gs with "AlignToGrid=bool(true)" > /dev/null 2>&1
open /boot/home/users/user/g500; sleep 8
hey $T set Frame of Window g500 to "BRect(84, 48, 500, 700)" > /dev/null 2>&1
open /boot/home/users/user/g500d; sleep 5
hey $T set Frame of Window g500d to "BRect(540, 48, 1000, 700)" > /dev/null 2>&1
sleep 3
say "click 300 680"; sleep 1
say "keys alt 1"; sleep 4
say "keys alt a"; sleep 3
# wait for the files: under load on the host the move can take a while
g3wait() {
	k=0
	while [ $k -lt 40 ] && [ "$(ls /boot/home/users/user/g500d | wc -l)" -lt 500 ]; do
		sleep 1; k=$((k + 1))
	done
}
say "drag $((L + 20)) $((P + 22)) 760 360"; sleep 2
note "G3 drop 500: $($tc ping g500d)"
g3wait
if [ "$(ls /boot/home/users/user/g500d | wc -l)" -eq 0 ]; then
	# The QMP drag has fixed waits; when the host is busy Tracker can miss
	# the start of the drag. Once more, and noted.
	note "G3 nothing arrived; the drag is done once more"
	shot grid-drop-500-first
	say "drag $((L + 20)) $((P + 22)) 760 360"; sleep 2
	g3wait
fi
shot grid-drop-500
note "G3 after the drop: $(ls /boot/home/users/user/g500d | wc -l) files in g500d (want 500)"
note "G3 tracker $(alive)"
hey $T quit Window g500 > /dev/null 2>&1
hey $T quit Window g500d > /dev/null 2>&1; sleep 2
rm -rf /boot/home/users/user/g500 /boot/home/users/user/g500d
note "file operations: tracker $(alive)"
r=0
for f in /boot/home/users/user/Desktop/*.report; do
	[ -f "$f" ] || continue
	r=$((r + 1))
	cp "$f" "$out/report-$r.txt"
	note "report-$r: $f"
done
note "end $(date)"
# the notes and the file system reach the disk before the run stops
sync; sleep 2
say "done"
