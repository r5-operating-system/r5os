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
# after "Show file name extensions" is checked on the page, the page on its
# Windows, Disk mount, Desktop and Volume icons tabs, the Tracker
# preferences program, an Open panel of StyledEdit, a rename, and the
# names after the host changes the Word type's extensions. Revert,
# Defaults and the page following Tracker are checked by value.

S=application/x-vnd.R5OS-Settings
T=application/x-vnd.Be-TRAK
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
shot() { sleep 3; say "shot $1"; sleep 4; }
value() {
	# what Tracker has now, from its own answer to an empty 'R5ts' (without
	# -s: hey -s keeps the reply to itself)
	hey $T R5ts 2> /dev/null | grep -i -A1 "$1" | grep -i -o -m1 "true\|false" \
		| tr 'A-Z' 'a-z'
}
page_value() {
	# what a control on the Tracker page shows (1 checked, 0 not)
	# hey prints  "result" (B_INT32_TYPE) : 1 (0x00000001); the first line
	# ("Reply BMessage(B_REPLY):") has a colon too, so look for "result"
	hey $S get Value of View $1 of Window 0 2> /dev/null \
		| grep -i -m1 '"result"' | sed 's/.*) *: *\(-*[0-9]*\).*/\1/'
}
page_shown() {
	# false while the Tracker page is on screen: BView's "Hidden" property
	# is IsHidden(), which counts the parents (Home hides the page's card)
	hey $S get Hidden of View "tracker page" of Window 0 2> /dev/null \
		| grep -i -m1 '"result"' | grep -i -o "true\|false"
}
WORD=application/vnd.openxmlformats-officedocument.wordprocessingml.document
ext_attr() {
	# the Word type's extensions attribute in this account's own database
	listattr -l "$(finddir B_USER_SETTINGS_DIRECTORY)/mime_db/$WORD" \
		2> /dev/null | grep -i "extens" | tr -s ' \t' ' '
}
SEEN=0
debug_lines() {
	# the r5-ext-debug lines of the syslog that are new since the last
	# call, sent to the serial port too (a copy of the syslog taken from
	# outside may stop early); never this script's own lines, which the
	# syslog also holds
	local total
	total=$(wc -l < /var/log/syslog 2> /dev/null || echo 0)
	[ "$total" -lt "$SEEN" ] && SEEN=0
	tail -n +$((SEEN + 1)) /var/log/syslog 2> /dev/null | head -n $((total - SEEN)) \
		| grep "r5-ext-debug" | grep -v "trtest:" \
		| while read -r line; do say "dbg $line"; done
	SEEN=$total
}
window_button() {
	# the Settings window's Revert ('r5sr') or Defaults ('r5sd')
	hey -s $S $1 of Window 0 > /dev/null 2>&1
}
page_tab() {
	# a segment of the page's tabs, then the message the segment sends
	hey -s $S set Value of View tabs of Window 0 to $1 > /dev/null 2>&1
	hey -s $S r5tT of View "tracker page" of Window 0 > /dev/null 2>&1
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

# Revert: check the box, then the window's Revert puts back what the page
# was opened with (hidden)
hey -s $S r5sh of Window 0 > /dev/null 2>&1
hey -s $T Tstw > /dev/null 2>&1
sleep 5
page_box ShowFileExtensions 1
sleep 3
say "revert before: Tracker $(value ShowFileExtensions), page $(page_value ShowFileExtensions)"
window_button r5sr
sleep 3
say "revert after (want false 0): Tracker $(value ShowFileExtensions), page $(page_value ShowFileExtensions)"

# Defaults (TrackerDefaults.h): hide dotfiles on and list folders first
# off, then Defaults gives off, on, and extensions hidden
page_box HideDotFiles 1
page_box SortFolderNamesFirst 0
sleep 2
window_button r5sd
sleep 3
say "defaults (want false true false): HideDotFiles $(value HideDotFiles), SortFolderNamesFirst $(value SortFolderNamesFirst), ShowFileExtensions $(value ShowFileExtensions)"

# the page follows a change made in Tracker itself (as its menus do)
hey -s $T R5ts with "HideDotFiles=bool(true)" > /dev/null 2>&1
sleep 3
say "page follows Tracker (want 1): HideDotFiles box $(page_value HideDotFiles)"
hey -s $T R5ts with "HideDotFiles=bool(false)" > /dev/null 2>&1
sleep 2

# Desktop tab: the Disks icon, then the volumes again (the default)
page_tab 1
sleep 2
hey -s $S set Value of View ShowDisksIcon of Window 0 to 1 > /dev/null 2>&1
hey -s $S r5tC of View "tracker page" of Window 0 > /dev/null 2>&1
sleep 4
say "desktop disks (want true false): ShowDisksIcon $(value ShowDisksIcon), MountVolumesOntoDesktop $(value MountVolumesOntoDesktop)"
shot desktop-disks
hey -s $S set Value of View MountVolumesOntoDesktop of Window 0 to 1 \
	> /dev/null 2>&1
hey -s $S r5tC of View "tracker page" of Window 0 > /dev/null 2>&1
sleep 4
say "desktop volumes (want false true): ShowDisksIcon $(value ShowDisksIcon), MountVolumesOntoDesktop $(value MountVolumesOntoDesktop)"

# Volume icons tab with the colour picker
page_tab 2
shot page-volume-icons

# the Tracker preferences program opens the page too (Settings on Home
# first, so the page shown proves it)
# page_value is empty on Home (no such view) and a number on the page
hey -s $S r5sh of Window 0 > /dev/null 2>&1
sleep 3
say "prefs before (want hidden true): $(page_shown)"
open application/x-vnd.Haiku-TrackerPreferences > /dev/null 2>&1 \
	|| say "no TrackerPreferences program"
sleep 6
say "prefs after (want hidden false): $(page_shown)"
shot prefs-program

# an Open panel of another program: a Word file in the home folder, at
# the top of the list (folders not first for this step, "AAA" first)
PANEL="$(finddir B_USER_DIRECTORY)/AAA PanelTest.docx"
echo test > "$PANEL"
settype -t application/vnd.openxmlformats-officedocument.wordprocessingml.document \
	"$PANEL"
hey -s $T R5ts with "SortFolderNamesFirst=bool(false)" > /dev/null 2>&1
/boot/system/apps/StyledEdit > /dev/null 2>&1 &
sleep 5
say "act openpanel: Alt+O in StyledEdit, the panel shows the home folder (AAA PanelTest at the top, no .docx)"
sleep 12
shot open-panel
say "act closepanel: Escape, then close StyledEdit"
sleep 6
hey -s $T R5ts with "SortFolderNamesFirst=bool(true)" > /dev/null 2>&1

# rename with the extension hidden: the host types after this line
hey -s $T set Active of Window ExtTest to true > /dev/null 2>&1
view Ticn
say "act rename Document: type-ahead doc, F2, type Report, Enter"
sleep 20
say "after rename $(ls | tr '\n' '|')"
shot renamed

# the extension cache: docx is dropped from the Word type and added back;
# Report and the long name must show .docx within a few seconds. A
# "mimeext" helper next to this script (BMimeType::SetFileExtensions) does
# it here, as this account; without one the host is asked to.
# who changes the type matters: an account's own database (MULTIUSER.md)
MIMEEXT="$(dirname "$0")/mimeext"
say "cache: this script runs as $(id -u) $(id -un)"
# what came before, once: the registrar's start, Tracker's watchers
debug_lines
say "cache: attribute before: $(ext_attr)"
debug_lines
if [ -x "$MIMEEXT" ]; then
	say "cache: $("$MIMEEXT" $WORD drop docx 2>&1)"
else
	say "act cache-drop"
fi
sleep 10
say "cache: attribute after drop: $(ext_attr)"
shot cache-dropped
debug_lines
if [ -x "$MIMEEXT" ]; then
	say "cache: $("$MIMEEXT" $WORD add docx 2>&1)"
else
	say "act cache-add"
fi
sleep 10
say "cache: attribute after add: $(ext_attr)"
shot cache-added
debug_lines

say "done $(date +%T)"
