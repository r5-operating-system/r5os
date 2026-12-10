#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Three Tracker bugs from the 7 Dec stick, in QEMU:
# 1. Tracker crashed in IconCacheEntry::IconHitTest() on a mouse move: the
#    mouse is swept over the icons of a folder, and Tracker must still be the
#    same team, with no IconHitTest in the syslog.
# 2. A Writan document showed no icon at all: a preview in Media:Thumbnail
#    with no visible pixel (blank.odt, written as Writan writes it, through
#    "trcopy thumb ... blank") must show the document's own icon; a page
#    preview (page.odt) the page; no preview (doc.odt) the document's icon.
# 3. Arrange automatically: turned on through the window's own menu message,
#    then a new file, then a narrower window; the screenshots show the order.
# 5. Long names are shortened to their cell in icon view (no holes when
#    arranged) and shown whole in a tooltip; selected, the whole name shows on
#    more lines under the icon, over the icons below, without moving them
#    (click, Escape, rubber band, empty click, Select all, type-ahead, arrow
#    keys, rename); an empty .txt opens in StyledEdit instead of
#    "Unsupported format".
# Owner steps (Writan cannot be driven from here): a new Writan document saved
# as Document.docx in Home shows the DOCX icon (blue label), not the generic
# two sheets; the same for .odt (green label).
# 4. A Terminal opened from the Deskbar menu while Tracker is not running
#    starts in the home folder: Tracker is killed, Deskbar gets the
#    B_REFS_RECEIVED its menu sends then, and "pwd" typed in that Terminal
#    writes the file pwdq into its current folder, which must be the home.
#
#   TRTEST_GUEST=scripts/tracker-icons-guest.sh \
#   TRTEST_EXTRA=/path/to/trcopy:/path/to/doc.odt \
#   scripts/qemu-tracker-cleanup.py IMAGE OUT
# trcopy: scripts/trcopy.cpp; doc.odt: scripts/make-icons-test.py.

T=application/x-vnd.Be-TRAK
out=/boot/home/users/user/trtest-out
tc=/boot/home/users/user/trcopy
d=/boot/home/users/user/it
mkdir -p "$out"
chmod +x $tc
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
shot() { sleep 3; say "shot $1"; sleep 3; }
note() { echo "$*" >> "$out/notes.txt"; sync; }
oneline() { tr '\n' ';'; }
tracker() { ps | grep '/Tracker' | grep -v grep | tr -s ' ' | sed 's/^ //' | cut -d' ' -f2 | head -1; }
grid() {
	timeout 10 hey -s $T R5gs 2> /dev/null | grep -i "AlignToGrid\|AutoArrange" \
		| tr -s ' \n' ' '
}

say start
n=0
while [ $n -lt 40 ] && ! hey application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date), id: $(id)"
note "guest script folder (from the session): $(pwd)"

# ---- the folder ------------------------------------------------------------
mkdir -p $d
for name in c-third a-first b-second; do
	echo "$name" > $d/$name.txt
	sleep 1
done
cp /boot/home/users/user/doc.odt $d/doc.odt
cp /boot/home/users/user/doc.odt $d/blank.odt
cp /boot/home/users/user/doc.odt $d/page.odt
mimeset -f $d
note "type: $(catattr -d BEOS:TYPE $d/doc.odt 2>&1)"
note "blank: $($tc thumb $d/blank.odt blank)"
note "page: $($tc thumb $d/page.odt page)"
note "blank.odt preview: $($tc thumbinfo $d/blank.odt)"
note "page.odt preview: $($tc thumbinfo $d/page.odt)"
note "doc.odt preview: $($tc thumbinfo $d/doc.odt)"
note "grid at start: $(grid)"

open $d
sleep 6
hey $T set Frame of Window it to "BRect(80,80,720,420)" > /dev/null 2>&1
sleep 8
shot icons
note "doc.odt preview after the window: $($tc thumbinfo $d/doc.odt)"

# ---- the mouse over every icon, to every edge ----------------------------------
before=$(tracker)
y=120
while [ $y -le 330 ]; do
	x=84
	while [ $x -le 716 ]; do
		say "move $x $y"
		x=$((x + 7))
	done
	y=$((y + 3))
done
sleep 5
after=$(tracker)
note "sweep: Tracker team before $before, after $after (want the same)"
note "crash in the syslog (want none): $(grep -c 'IconHitTest\|Segment violation' /var/log/syslog)"
shot after-sweep

# ---- Arrange automatically --------------------------------------------------
note "arrange: $($tc arrange it)"
sleep 4
note "grid after arrange: $(grid)"
shot arranged
echo new > $d/aa-new.txt
sleep 5
shot arranged-new
hey $T set Frame of Window it to "BRect(80,80,420,420)" > /dev/null 2>&1
sleep 5
shot arranged-narrow

# ---- long names: shortened to the cell, no holes, full name on hover --------
# Two long names between short ones: with the names cut to their cell every
# icon keeps the next cell (no empty cell after a long name).
echo x > "$d/b-a-rather-long-file-name-for-the-grid.txt"
echo x > "$d/b-another-quite-long-name.txt"
hey $T set Frame of Window it to "BRect(80,80,720,420)" > /dev/null 2>&1
sleep 6
shot long-names
# the mouse on the first long name (second row of a 640 wide window,
# found on the shot); the tooltip shows the whole name after a moment
say "move 300 230"
sleep 3
shot long-name-hover
# Selected, a shortened name shows whole on more lines under the icon, over
# what lies below; the icons do not move. Every way to select and deselect,
# each shot with no leftover text where an overlay was:
say "click 300 230"
shot sel-click
say "key esc"
shot sel-escape
# rubber band from empty space at the lower right over the long names
say "drag 700 400 260 200"
shot sel-band
say "click 700 400"
shot sel-cleared
say "keys alt a"
shot sel-all
say "key esc"
sleep 2
# type-ahead to the first long name, then the arrow keys move the selection
say "key b"
shot sel-typeahead
say "key right"
shot sel-arrow-right
say "key left"
shot sel-arrow-left
# rename: the field shows, not the overlay; Escape gives the overlay back
say "key f2"
shot sel-rename
say "key esc"
shot sel-rename-done
say "key esc"
sleep 2
rm -f "$d/b-a-rather-long-file-name-for-the-grid.txt" 	"$d/b-another-quite-long-name.txt"
sleep 3

# ---- an empty .txt opens in StyledEdit -----------------------------------------
: > $d/empty.txt
mimeset -f $d/empty.txt
note "empty.txt type: $(catattr -d BEOS:TYPE $d/empty.txt 2>&1)"
open $d/empty.txt
sleep 6
note "StyledEdit window (want empty.txt, not an alert): $(hey application/x-vnd.Haiku-StyledEdit get Title of Window 0 2>&1 | grep -i result | oneline)"
shot empty-txt
hey application/x-vnd.Haiku-StyledEdit quit > /dev/null 2>&1
sleep 2

# ---- the owner's steps: the home folder, a narrow window made wide -------------
# 0-last.txt is the newest file but first by name: by name it lands before
# Desktop, by date it stays last. The shots show which order the window uses.
h=$(finddir B_USER_DIRECTORY)
note "home view state: $(listattr $h 2>&1 | grep -i trk | oneline)"
cp /boot/home/users/user/doc.odt $h/Document.odt
echo last > $h/0-last.txt
open $h
sleep 6
hw=$(basename $h)
hey $T set Frame of Window $hw to "BRect(80,80,420,500)" > /dev/null 2>&1
sleep 5
shot home-narrow
hey $T set Frame of Window $hw to "BRect(80,80,1000,500)" > /dev/null 2>&1
sleep 5
shot home-wide
rm -f $h/Document.odt $h/0-last.txt
hey $T quit Window $hw > /dev/null 2>&1
sleep 2

note "arrange off: $($tc arrange it)"
sleep 2
note "grid at the end: $(grid)"
note "Tracker at the end: $(tracker) (want $before)"

# ---- a Terminal from the Deskbar menu, Tracker not running --------------------
home=$(finddir B_USER_DIRECTORY)
rm -f "$home/pwdq" /boot/system/var/root/pwdq
kill "$(tracker)"
sleep 2
note "Tracker after kill (want empty or a new team): $(tracker)"
note "deskbar: $($tc refsto application/x-vnd.Be-TSKB /boot/system/apps/Terminal)"
sleep 8
for k in p w d; do say "key $k"; done
say "keys shift dot"
for k in p w d q; do say "key $k"; done
say "key ret"
sleep 3
shot terminal-from-deskbar
note "pwd in that Terminal (want $home): $(cat "$home/pwdq" 2>&1 | oneline)"
note "pwdq in root's home (want none): $(ls /boot/system/var/root/pwdq 2>&1)"

note "end $(date)"
say done
