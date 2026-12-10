#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Quick Preview in QEMU (docs/design/TRACKER-2027.md, section 1): Space in a
# Tracker window, the arrows through the folder with the selection
# following, a text, a folder, a file without a preview, more than one file
# selected, Esc and Space to close, Enter to open, and the preview button on
# the file under the mouse. The files are selected with /boot/home/users/user/trcopy
# (scripts/trcopy.cpp); keys and the mouse come from the host.
#   TRTEST_GUEST=scripts/quickpreview-guest.sh \
#   TRTEST_EXTRA=/path/to/trcopy scripts/qemu-tracker-cleanup.py IMAGE OUT

T=application/x-vnd.Be-TRAK
QP=application/x-vnd.R5-QuickPreview
out=/boot/home/users/user/trtest-out
tc=/boot/home/users/user/trcopy
d=/boot/home/users/user/qp
mkdir -p "$out"
chmod +x $tc
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
shot() { sleep 3; say "shot $1"; sleep 3; }
note() { echo "$*" >> "$out/notes.txt"; }
title() {
	t=$(hey $QP get Title of Window 0 2> /dev/null \
		| sed -n 's/.*"result".*: "\(.*\)"$/\1/p' | head -1)
	[ -n "$t" ] && echo "$t" || echo "(no window)"
}
selected() {
	hey $T get Selection of Poses of Window qp 2> /dev/null \
		| sed -n 's/.*path="\([^"]*\)".*/\1/p' | sed 's,.*/,,' | tr '\n' ' '
}
running() { if hey $QP get Title of Window 0 > /dev/null 2>&1; then echo yes; else echo no; fi; }

say start
n=0
while [ $n -lt 40 ] && ! hey application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"
shot qp-desktop

mkdir -p $d/c-folder
printf 'Quick Preview\n\nA plain text file, shown as text.\nSecond line.\n' \
	> $d/a-notes.txt
# a picture: the screen itself (the image has no picture file)
screenshot -s $d/b-picture.png > /dev/null 2>&1
[ -f $d/b-picture.png ] || screenshot $d/b-picture.png > /dev/null 2>&1
note "picture: $(ls -l $d/b-picture.png 2>&1)"
echo one > $d/c-folder/one.txt
echo two > $d/c-folder/two.txt
dd if=/dev/urandom of=$d/d-blob bs=1024 count=8 2> /dev/null
ls /boot/system/apps/QuickPreview > /dev/null 2>&1 \
	&& note "installed: yes" || note "installed: no"

open $d; sleep 8
f=$(hey $T get Frame of Window qp 2> /dev/null | sed -n 's/.*BRect(\([^)]*\)).*/\1/p' \
	| tr -d ',' | sed 's/[.][0-9]*//g' | head -1)
note "qp window: $f"

# ---- Space on the picture, the arrows, the selection follows ------------
note "select: $($tc select qp $d/b-picture.png)"
say "key spc"; sleep 6
note "space -> $(title) (want b-picture.png)"
shot qp-picture
say "key right"; sleep 5
note "right -> $(title); tracker selection: $(selected)"
shot qp-next
say "key right"; sleep 5
note "right -> $(title); tracker selection: $(selected)"
shot qp-other
say "key left"; sleep 3
say "key left"; sleep 3
say "key left"; sleep 5
note "left x3 -> $(title) (want c-folder, folders come first); tracker selection: $(selected)"
shot qp-text
say "key spc"; sleep 4
note "space again closes: running=$(running) (want no)"

# ---- more than one file: only those -------------------------------------
note "select two: $($tc select qp $d/a-notes.txt $d/c-folder)"
say "key spc"; sleep 6
note "two: $(title) (want c-folder)"
shot qp-two-folder
say "key right"; sleep 5
note "two, right -> $(title) (want a-notes.txt)"
shot qp-two-text
say "key right"; sleep 4
note "two, right at the end -> $(title) (want a-notes.txt)"
say "key esc"; sleep 4
note "esc closes: running=$(running) (want no)"

# ---- Enter opens with the preferred application -------------------------
note "select: $($tc select qp $d/a-notes.txt)"
say "key spc"; sleep 6
say "key ret"; sleep 6
note "enter: preview running=$(running) (want no)"
note "StyledEdit: $(hey application/x-vnd.Haiku-StyledEdit get Title of Window 0 2>&1 | sed -n 's/.*"result".*: "\(.*\)"$/\1/p' | head -1)"
hey application/x-vnd.Haiku-StyledEdit quit > /dev/null 2>&1; sleep 2

# ---- the preview button on the file under the mouse ---------------------
if [ -n "$f" ]; then
	set -- $f
	# list view (Window > List view), then rest on the first rows
	say "keys alt 3"; sleep 3
	say "move $(($1 + 60)) $(($2 + 86))"; sleep 3
	shot qp-hover-list-1
	say "move $(($1 + 60)) $(($2 + 103))"; sleep 3
	shot qp-hover-list-2
	say "keys alt 1"; sleep 3
	say "move $(($1 + 45)) $(($2 + 110))"; sleep 3
	shot qp-hover-icon
fi
note "tracker: $(if hey $T get Window 0 > /dev/null 2>&1; then echo alive; else echo gone; fi)"

r=0
for f in /boot/home/users/user/Desktop/*.report; do
	[ -f "$f" ] || continue
	r=$((r + 1))
	cp "$f" "$out/report-$r.txt"
	note "report-$r: $f"
done
note "end $(date)"
say "done"
