#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# File name extensions and the Settings page Tracker in QEMU (#4984), the
# guest side. Plant it in the home folder and start it from the
# UserBootscript, like scripts/deskbar-styles-guest.sh. It says on the
# serial port what is on screen ("trtest: shot NAME"); the host takes the
# screendump then. The setting is changed on the Settings page itself: hey
# sets the check box and sends the page the message the check box sends.
#
# Shots: icon and list view with extensions hidden (the default), the same
# after "Show file name extensions" is checked on the page, the page itself
# on its Windows and Disk mount tabs, and a rename.

S=application/x-vnd.R5OS-Settings
T=application/x-vnd.Be-TRAK
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
shot() { sleep 3; say "shot $1"; sleep 4; }
value() {
	# what Tracker has now, from its own answer to an empty 'R5ts'
	hey -s $T R5ts 2> /dev/null | grep -A1 "\"$1\"" | tr -d '\n' \
		| sed 's/.*\(true\|false\).*/\1/'
}
view() {
	# kIconMode 'Ticn', kListMode 'Tlst' (PoseView.h), to the folder window
	hey -s $T $1 of Window ExtTest > /dev/null 2>&1
}
page_box() {
	# check box $1 on the Tracker page to $2 (0 or 1), then the message the
	# check box sends ('r5tC'), so the page applies it as after a click
	hey -s $S set Value of View $1 of Window 0 to $2 > /dev/null 2>&1
	hey -s $S r5tC of View "tracker page" of Window 0 > /dev/null 2>&1
}

say "start $(date +%T)"
sleep 25

DIR=$(finddir B_USER_DIRECTORY)/ExtTest
rm -rf "$DIR"
mkdir -p "$DIR"
cd "$DIR" || exit 1
# a Word file, a text file, a file whose rest looks like a type, a version
# number, a name without extension, a type that does not match its name
echo test > Document.docx
settype -t application/vnd.openxmlformats-officedocument.wordprocessingml.document Document.docx
echo test > Notes.txt; settype -t text/plain Notes.txt
echo test > photo.jpg.txt; settype -t text/plain photo.jpg.txt
echo test > v1.2.txt; settype -t text/plain v1.2.txt
echo test > Readme; settype -t text/plain Readme
echo test > Mismatch.docx; settype -t text/plain Mismatch.docx
echo test > "A long report name for the cut.docx"
settype -t application/vnd.openxmlformats-officedocument.wordprocessingml.document \
	"A long report name for the cut.docx"
say "files $(ls | tr '\n' '|')"
say "ShowFileExtensions at start: $(value ShowFileExtensions)"

open "$DIR"
sleep 6
view Ticn
shot hidden-icon
view Tlst
shot hidden-list

# the Settings page, opened as Tracker's Settings… item opens it
hey -s $T Tstw > /dev/null 2>&1
sleep 8
shot page-windows-tab
page_box ShowFileExtensions 1
sleep 3
say "ShowFileExtensions after the page: $(value ShowFileExtensions)"
shot page-checked

# the folder window again, now with extensions
hey -s $T set Active of Window ExtTest to true > /dev/null 2>&1
view Ticn
shot shown-icon
view Tlst
shot shown-list

# back to hidden from the page, then Revert would give "shown" again; the
# host clicks Revert after this shot if it checks Revert
page_box ShowFileExtensions 0
sleep 3
say "ShowFileExtensions after unchecking: $(value ShowFileExtensions)"

# Tracker's Mount menu item: the page on its Disk mount tab
hey -s $T Tram > /dev/null 2>&1
sleep 6
shot page-disk-mount

# rename with the extension hidden: the host types after this line
hey -s $T set Active of Window ExtTest to true > /dev/null 2>&1
view Ticn
say "act rename Document: select it, press Enter, type Report, Enter"
sleep 20
say "after rename $(ls | tr '\n' '|')"
shot renamed

say "done $(date +%T)"
