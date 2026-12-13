#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU checks for the Haiku ticket fixes that need a real mouse, real keys
# or a field filled in: #5371, #5377, #5380, #5385, #5386 and #5388.
# The guest side, run as the signed-in person from the UserBootscript:
#
#   TRTEST_GUEST=scripts/haiku-fixes-input-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# Fields are filled and menu items invoked with hey; what must be a real
# event goes to the host as a line on the serial port, which it sends with
# QEMU's tablet and keyboard: "click X Y", "move X Y", "down X Y" (left
# button pressed), "up X Y" (released), "key QCODE", "keys QCODE...".
# Positions are screen pixels, from the window and view frames hey reports.
# Every result is one line "trtest: <pr> PASS|FAIL|INFO <what>" on the
# serial port and in OUT/notes.txt; "trtest: shot <name>" asks for a
# screendump about 3 s later.

# Under the harness PATH is a shell variable but not exported, so timeout
# and every other child that searches PATH found nothing. Exported here;
# commands under timeout also use their full path.
PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
out=/boot/home/users/user/trtest-out
h=/boot/home/users/user
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
shot() { sleep 3; say "shot $1"; sleep 4; }
result() { say "$*"; note "$*"; }
pass() { result "$1 PASS $2"; }
fail() { result "$1 FAIL $2"; }
info() { result "$1 INFO $2"; }
oneline() { tr '\n' ' ' | tr -s ' '; }

# hh is hey with a time limit: a window whose thread waits in a synchronous
# BAlert::Go() never answers a scripting message, and hey has no time limit
# of its own. hey -o prints only the value of a number, string or bool. A
# named value needs its type (which=int32(2)), or hey sends it as a string;
# a value of digits only is an int32, so a text field gets "7 ", not "7".
hh() { timeout 5 /bin/hey "$@"; }
# frame SIGNATURE SPECIFIER...: "left top right bottom" in whole pixels, in
# the coordinates of the parent (the screen for a window)
frame() {
	sig=$1; shift
	hh "$sig" get Frame of "$@" 2> /dev/null \
		| sed -n 's/.*BRect(\([^)]*\)).*/\1/p' | tr -d ',' \
		| sed 's/[a-z]*://g; s/[.][0-9]*//g' | head -1
}
running() { hh -s "$1" count Window > /dev/null 2>&1; }
windows() {
	n=$(hh -o "$1" count Window 2> /dev/null | head -1)
	case "$n" in ''|*[!0-9]*) echo 0;; *) echo "$n";; esac
}
# visible SIGNATURE: how many of its windows are shown (tool tips count)
visible() {
	c=$(windows "$1"); i=0; v=0
	while [ "$i" -lt "$c" ]; do
		[ "$(hh -o "$1" get Hidden of Window $i 2> /dev/null)" = false ] \
			&& v=$((v + 1))
		i=$((i + 1))
	done
	echo $v
}
# window SIGNATURE TITLE: the index of the first window with that title
window() {
	c=$(windows "$1"); i=0
	while [ "$i" -lt "$c" ]; do
		t=$(hh -o "$1" get Title of Window $i 2> /dev/null | head -1)
		[ "$t" = "$2" ] && { echo $i; return 0; }
		i=$((i + 1))
	done
	return 1
}
wait_window() {
	k=0
	while [ $k -lt "$3" ]; do
		window "$1" "$2" && return 0
		sleep 1; k=$((k + 1))
	done
	return 1
}
answer() {
	timeout 10 /bin/hey "$1" 'ALTB' Window "$2" with which="int32($3)" \
		> /dev/null 2>&1 &
	sleep 3
}
quit_app() { hh "$1" quit > /dev/null 2>&1; sleep 2; }
activate() { hh "$1" set Active of Window "${2:-0}" to true > /dev/null 2>&1; sleep 1; }
# win_of SIGNATURE VIEWNAME: the index of the window that has that view.
# Run 1: "Window 0" was not the document window in StyledEdit, FileTypes or
# Backgrounds ("Cannot find view"), so no window is taken by its index.
win_of() {
	c=$(windows "$1"); i=0
	while [ "$i" -lt "$c" ]; do
		hh -s "$1" get Frame of View "$2" of Window $i > /dev/null 2>&1 \
			&& { echo $i; return 0; }
		i=$((i + 1))
	done
	return 1
}
# dump_windows SIGNATURE LABEL: every window's title, whether it is hidden
# and the names of its top views, in the notes
dump_windows() {
	c=$(windows "$1"); i=0
	while [ "$i" -lt "$c" ]; do
		t=$(hh -o "$1" get Title of Window $i 2>&1 | head -1)
		hd=$(hh -o "$1" get Hidden of Window $i 2>&1 | head -1)
		k=$(hh -o "$1" count View of Window $i 2>&1 | head -1)
		case "$k" in ''|*[!0-9]*) k=0;; esac
		names=""; j=0
		while [ $j -lt "$k" ] && [ $j -lt 12 ]; do
			names="$names [$(hh -o "$1" get InternalName of View $j of \
				Window $i 2>&1 | head -1)]"
			j=$((j + 1))
		done
		note "$2 window $i '$t' hidden=$hd views:$names"
		i=$((i + 1))
	done
}
# window_like SIGNATURE TEXT: the first window whose title contains TEXT
window_like() {
	c=$(windows "$1"); i=0
	while [ "$i" -lt "$c" ]; do
		t=$(hh -o "$1" get Title of Window $i 2> /dev/null | head -1)
		case "$t" in *"$2"*) echo $i; return 0;; esac
		i=$((i + 1))
	done
	return 1
}
# type_word WORD: lower-case letters and digits as real key presses
type_word() {
	w=$1
	while [ -n "$w" ]; do
		c=${w%"${w#?}"}; w=${w#?}
		say "key $c"
		sleep 0.3
	done
}
# click_in SIGNATURE WINDOW NAME [RIGHT]: a real click in that view, RIGHT
# pixels from its right edge (default: the middle), echoes the frame
click_in() {
	v=$(view_at "$1" "$2" "$3")
	[ -z "$v" ] && return 1
	set -- $v ${4:-}
	if [ -n "$5" ]; then cx=$(($3 - $5)); else cx=$((($1 + $3) / 2)); fi
	say "click $cx $((($2 + $4) / 2))"
	sleep 1
	echo "$1 $2 $3 $4"
}
# view_at SIGNATURE WINDOW NAME: "left top right bottom" of the named view
# on the screen. The views are walked by index from the window's top view,
# adding up the frames (each is in its parent's coordinates).
view_at() {
	vsig=$1; vwin=$2; vname=$3
	set -- $(frame "$vsig" Window "$vwin")
	[ -z "$4" ] && return 1
	vwl=$1; vwt=$2
	q=/tmp/trtest-views
	echo "Window $vwin|0|0" > $q
	steps=0
	while [ -s $q ] && [ $steps -lt 300 ]; do
		IFS='|' read -r vpath ox oy < $q
		sed -i '1d' $q
		c=$(hh -o "$vsig" count View of $vpath 2> /dev/null | head -1)
		case "$c" in ''|*[!0-9]*) c=0;; esac
		i=0
		while [ $i -lt "$c" ]; do
			steps=$((steps + 1))
			p="View $i of $vpath"
			set -- $(frame "$vsig" $p)
			if [ -n "$4" ]; then
				l=$((ox + $1)); t=$((oy + $2))
				nm=$(hh -o "$vsig" get InternalName of $p 2> /dev/null | head -1)
				if [ "$nm" = "$vname" ]; then
					echo "$((vwl + l)) $((vwt + t)) $((vwl + l + $3 - $1))" \
						"$((vwt + t + $4 - $2))"
					rm -f $q
					return 0
				fi
				echo "$p|$l|$t" >> $q
			fi
			i=$((i + 1))
		done
	done
	rm -f $q
	return 1
}
# glide X1 Y1 X2 Y2 STEPS: the pointer in STEPS moves, the button as it is
glide() {
	k=1
	while [ $k -le "$5" ]; do
		say "move $(($1 + ($3 - $1) * k / $5)) $(($2 + ($4 - $2) * k / $5))"
		sleep 0.4
		k=$((k + 1))
	done
}

SE=application/x-vnd.Haiku-StyledEdit
MP=application/x-vnd.Haiku-MediaPlayer
FT=application/x-vnd.Haiku-FileTypes
ST=application/x-vnd.R5OS-Settings
IS=application/x-vnd.Be-input_server
CM=application/x-vnd.Haiku-CharacterMap
IN=application/x-vnd.Haiku-Input
TR=application/x-vnd.Be-TRAK
APPS=/boot/system/apps
PREFS=/boot/system/preferences

say start
n=0
while [ $n -lt 40 ] && ! hh application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"
note "id: $(id)"
shot hfi-desktop                     # the host learns the screen size

# ---- #5377 FileTypes: an empty rule removes the rule (R5 #939) -------------
setmime -set text/x-r5test -short "R5 test" -sniffRule '0.5 ("R5TEST")' \
	>> "$out/notes.txt" 2>&1
mt=$h/config/settings/beos_mime/text/x-r5test
note "5377 rule before: $(catattr META:sniffer_rule $mt 2>&1 | oneline)"
quit_app $FT
$PREFS/FileTypes -type text/x-r5test > /dev/null 2>&1 &
sleep 8
w=$(window $FT FileTypes) || w=0
r=$(hh -o $FT get Value of View rule of Window $w 2> /dev/null)
note "5377 rule field: '$r'"
case "$r" in *R5TEST*)
	len=$(hh -o $FT count Text of View _input_ of View rule of Window $w)
	hh $FT set Text "[0" to "$len]" of View _input_ of View rule of Window $w \
		> /dev/null 2>&1
	note "5377 rule field now: '$(hh -o $FT get Value of View rule of Window $w)'"
	hh $FT 'rule' Window $w > /dev/null 2>&1
	sleep 3
	if wait_window $FT "FileTypes request" 3 > /dev/null; then
		shot 5377-empty-rule-alert
		fail 5377 "an empty rule gives the 'not valid' alert"
		answer $FT "$(window $FT "FileTypes request")" 0
	else
		pass 5377 "an empty rule gives no alert"
	fi
	a=$(catattr META:sniffer_rule $mt 2>&1 | oneline)
	note "5377 rule after: $a"
	case "$a" in *R5TEST*) fail 5377 "the rule is still stored: $a";;
		*) pass 5377 "the rule is removed from the type";; esac
	hh $FT set Value of View rule of Window $w to '0.5 ("abc' > /dev/null 2>&1
	hh $FT 'rule' Window $w > /dev/null 2>&1
	if wait_window $FT "FileTypes request" 6 > /dev/null; then
		shot 5377-invalid-rule-alert
		pass 5377 "an invalid rule still gives the alert"
		answer $FT "$(window $FT "FileTypes request")" 0
	else
		fail 5377 "no alert for the invalid rule 0.5 (\"abc"
	fi;;
*)	fail 5377 "FileTypes -type did not show text/x-r5test with its rule";;
esac
quit_app $FT

# ---- #5380 FileTypes app window: Save follows typing (R5 #437) -------------
# with its attributes: a plain cp drops BEOS:TYPE, and FileTypes then shows
# the file type window, not the application one (run 2)
rm -f $h/se-test
copyattr -d $APPS/StyledEdit $h/se-test
mimeset -f $h/se-test
# writable: StyledEdit in the package is read-only (0555), and the copy kept
# that mode, so FileTypes' _Save() could not open it read-write and returned
# without a word (round 11: Save stayed on after Alt+S, nothing persisted)
chmod u+w $h/se-test
note "5380 se-test mode: $(ls -l $h/se-test | cut -c1-10)"
note "5380 se-test type: $(catattr BEOS:TYPE $h/se-test 2>&1 | oneline)"
$PREFS/FileTypes $h/se-test > /dev/null 2>&1 &
sleep 8
dump_windows $FT 5380
fw=$(win_of $FT "short description") || fw=0
# File is the first menu and Save its first item; by index, not by label
note "5380 window $fw, first menu item: '$(hh -o $FT get Label of MenuItem 0 of \
	Menu 0 of MenuBar of Window $fw 2>&1 | head -1)'"
saved() {
	hh -o $FT get Enabled of MenuItem 0 of Menu 0 of MenuBar of \
		Window $fw 2> /dev/null | head -1
}
# Real keys (round 10): a scripted "set Value" changes the field without
# the key presses the fix listens to, so Save never saw a change.
e0=$(saved)
activate $FT $fw
note "5380 short description field: $(click_in $FT $fw "short description" 30)"
say "keys alt a"; sleep 1
type_word xyz
sleep 1
e1=$(saved)
say "keys alt s"
sleep 3
e2=$(saved)
note "5380 minor version field: $(click_in $FT $fw "version minor")"
say "keys alt a"; sleep 1
type_word 7
sleep 1
e3=$(saved)
say "keys alt s"
sleep 3
note "5380 Save enabled: start $e0, typed $e1, after Alt+S $e2, minor typed $e3"
[ "$e0" = false ] && [ "$e1" = true ] \
	&& pass 5380 "Save is enabled while the short description is typed" \
	|| fail 5380 "Save enabled: $e0 before, $e1 after typing the short description"
[ "$e2" = false ] && pass 5380 "Alt+S saved (Save gray again)" \
	|| fail 5380 "after Alt+S Save is '$e2'"
[ "$e3" = true ] && pass 5380 "Save is enabled while the minor version is typed" \
	|| fail 5380 "after typing the minor version Save is '$e3'"
activate $FT $fw
say "keys alt w"activate $FT $fw
say "keys alt w"
sleep 3
if window $FT "Save request" > /dev/null; then
	shot 5380-save-request
	fail 5380 "Alt+W asks 'Save changes before closing?'"
	answer $FT "$(window $FT "Save request")" 1
else
	pass 5380 "Alt+W closes without a question"
fi
quit_app $FT
$PREFS/FileTypes $h/se-test > /dev/null 2>&1 &
sleep 8
fw=$(win_of $FT "short description") || fw=0
d=$(hh -o $FT get Value of View "short description" of Window $fw)
m=$(hh -o $FT get Value of View "version minor" of Window $fw)
note "5380 reopened: short description '$d', minor '$m'"
[ "$d" = xyz ] && pass 5380 "the short description was saved" \
	|| fail 5380 "short description after reopening: '$d'"
[ "$m" = 7 ] && pass 5380 "the minor version was saved" \
	|| fail 5380 "minor version after reopening: '$m'"
shot 5380-reopened
quit_app $FT

# ---- #5385 CharacterMap: a drag straight up (R5 #3456) ---------------------
: > $h/trtest-drop.txt
quit_app $SE
$APPS/StyledEdit $h/trtest-drop.txt > /dev/null 2>&1 &
quit_app $CM
$APPS/CharacterMap > /dev/null 2>&1 &
sleep 8
dump_windows $SE 5385
dump_windows $CM 5385
cw=$(win_of $CM characters) || cw=0
sw=$(win_of $SE textview) || sw=0
hh $CM set Frame of Window $cw to "BRect(40,120,560,560)" > /dev/null 2>&1
hh $SE set Frame of Window $sw to "BRect(620,120,900,400)" > /dev/null 2>&1
sleep 2
cv=$(view_at $CM $cw characters)
sf=$(frame $SE Window $sw)
note "5385 character view $cv, StyledEdit $sf"
if [ -n "$cv" ] && [ -n "$sf" ]; then
	# "A" (round 10 pressed on the first row, control character 0, which
	# drops nothing): Basic Latin at 18 pt, 30 by 28 pixel cells, "A" in
	# the sixth column of the sixth row
	set -- $cv; px=$(($1 + 165)); py=$(($2 + 172))
	set -- $sf; sx=$((($1 + $3) / 2)); sy=$((($2 + $4) / 2))
	activate $CM $cw
	say "down $px $py"
	sleep 1
	glide $px $py $px 80 6           # straight up, out of the window
	shot 5385-dragging-up            # the code line under the grid says U+0041
	glide $px 80 $sx $sy 8
	sleep 1
	say "up $sx $sy"
	sleep 3
	n=$(hh -o $SE count Text of View textview of Window $sw)
	shot 5385-dropped
	[ "${n:-0}" -gt 0 ] 2> /dev/null \
		&& pass 5385 "the upward drag dropped a character in StyledEdit ($n bytes)" \
		|| fail 5385 "nothing dropped after the upward drag ('$n')"
else
	fail 5385 "no frames for CharacterMap's characters or StyledEdit"
fi

# ---- #5386 MediaPlayer: no time tool tip during a drag (R5 #3945) ----------
wav=$h/trtest.wav
{ printf 'RIFF\144\037\000\000WAVEfmt \020\000\000\000\001\000\001\000'
	printf '\100\037\000\000\100\037\000\000\001\000\010\000data\100\037\000\000'
	head -c 8000 /dev/zero | tr '\000' '\200'; } > $wav
quit_app $SE
quit_app $MP
$APPS/MediaPlayer $wav > /dev/null 2>&1 &
sleep 8
dump_windows $MP 5386
mw=$(win_of $MP "seek slider") || mw=0
hh $MP set Frame of Window $mw to "BRect(600,150,1000,450)" > /dev/null 2>&1
sleep 2
sk=$(view_at $MP $mw "seek slider")
cv=$(view_at $CM $cw characters)
note "5386 seek slider $sk, characters $cv"
if [ -n "$sk" ] && [ -n "$cv" ]; then
	set -- $sk; kx=$(($1 + ($3 - $1) / 3)); ky=$((($2 + $4) / 2))
	set -- $cv; px=$(($1 + 16)); py=$(($2 + 32))
	base=$(visible $MP)
	activate $MP $mw
	say "move $((kx - 6)) $ky"; sleep 0.5
	say "move $kx $ky"; sleep 3
	hover=$(visible $MP)
	shot 5386-hover
	# away, and wait until the hover tool tip is gone again (run 1: the
	# count was still 2 from the hover when the drag began)
	say "move $kx $((ky - 120))"
	k=0
	while [ $k -lt 15 ] && [ "$(visible $MP)" -gt "$base" ]; do
		sleep 1; k=$((k + 1))
	done
	rest=$(visible $MP)
	note "5386 after the hover, back to $rest shown windows in $k s"
	activate $CM $cw
	say "down $px $py"
	sleep 1
	glide $px $py $((px + 40)) $((py + 40)) 3
	glide $((px + 40)) $((py + 40)) $((kx - 6)) $ky 8
	say "move $kx $ky"; sleep 3
	drag=$(visible $MP)
	shot 5386-drag-hover
	glide $kx $ky $px $((py + 60)) 8
	say "up $px $((py + 60))"
	sleep 2
	note "5386 shown MediaPlayer windows: $base at rest, $hover hovering, $rest before the drag, $drag during the drag"
	[ "$hover" -gt "$base" ] \
		&& info 5386 "hovering shows the tool tip ($base to $hover windows)" \
		|| info 5386 "no tool tip window seen when hovering ($base, $hover): see shot 5386-hover"
	[ "$rest" -gt "$base" ] \
		&& info 5386 "the hover tool tip did not close in 15 s; see shot 5386-drag-hover"
	[ "$drag" -le "$rest" ] \
		&& pass 5386 "no time tool tip while a drag is over the seek bar" \
		|| fail 5386 "a tool tip shows during the drag ($base to $drag windows)"
else
	fail 5386 "no frames for the seek slider or CharacterMap"
fi
quit_app $MP
quit_app $CM

# ---- #5371 team monitor follows a new plain font (R5 #3785) ----------------
tm_width() {
	say "keys ctrl alt delete"
	sleep 4
	i=$(window $IS "Team monitor")
	f=$(frame $IS Window ${i:-0})
	shot "$1"
	say "key esc"
	sleep 2
	set -- $f
	[ -n "$3" ] && echo $(($3 - $1)) || echo 0
}
w1=$(tm_width 5371-team-monitor-before)
say "keys ctrl alt delete"; sleep 4
dump_windows $IS 5371
say "key esc"; sleep 2
# the Fonts page of Settings: Appearance only opens it (run 2)
quit_app $ST
$PREFS/Settings --page fonts > /dev/null 2>&1 &
sleep 8
dump_windows $ST 5371
aw=$(win_of $ST plain) || aw=0
old=$(hh -o $ST get Value of View "font size" of View plain of Window $aw)
note "5371 plain font size before: '$old'"
case "$old" in ''|*[!0-9]*) old=12;; esac
# The size goes in through the spinner's own Value property: BControl
# calls BSpinner::SetValue(), which invokes the spinner like a click on +
# does. Round 11: the clicks hit the top edge of the + button (view_at's
# frame was 14 pixels too high on this page), so only two of six took.
setsize() {
	hh $ST set Value of View "font size" of View plain of Window $aw \
		to "$1" > /dev/null 2>&1
	sleep 3
	hh -o $ST get Value of View "font size" of View plain of Window $aw
}
now=$(setsize 18)
note "5371 plain size spinner now: '$now'"
shot 5371-settings-18                # the plain preview line should be bigger
w2=$(tm_width 5371-team-monitor-18)
note "5371 plain size spinner back: '$(setsize $old)'"
w3=$(tm_width 5371-team-monitor-back)
quit_app $ST
note "5371 team monitor width: $w1 at $old, $w2 at $now, $w3 at $old again"
if [ "$w1" -gt 0 ] && [ "$w2" -gt 0 ]; then
	[ "$w2" -gt "$w1" ] && pass 5371 "the team monitor grows with plain 18 ($w1 to $w2)" \
		|| fail 5371 "the team monitor stays $w1 wide with plain 18 ($w2)"
	[ "$w3" -lt "$w2" ] && pass 5371 "and shrinks back ($w3)" \
		|| fail 5371 "it does not shrink back ($w3)"
else
	if [ "$now" = 18 ]; then
		info 5371 "the size spinner is 18; no team monitor frame by hey ($w1, $w2): compare shot 5371-settings-18 (bigger plain preview line) and 5371-team-monitor-before, -18 (bigger rows, icons and window) and -back"
	else
		fail 5371 "the plain font did not change to 18 ('$now'); the team monitor check did not run"
	fi
fi

# ---- #5388 Screenshot: the active window with focus follows mouse ---------
# (R5 #3222). Two Tracker windows of different sizes; the second becomes
# active by the pointer only.
quit_app $IN
$PREFS/Input > /dev/null 2>&1 &
sleep 8
dump_windows $IN 5388
iw=$(win_of $IN focus_mode) || iw=0
mode() {
	hh -o $IN get Value of View focus_mode of Window $iw 2> /dev/null | head -1
}
# Show the mouse page first. Input posts the focus mode message to the
# page that is shown (InputWindow::MessageReceived), and it opens on the
# keyboard, so in rounds 10 and 11 the change never reached the mouse
# settings: the pop-up said "Focus follows mouse", app_server did not.
inf=$(frame $IN Window $iw)
if [ -n "$inf" ]; then
	set -- $inf
	activate $IN $iw
	say "click $(($1 + 120)) $(($2 + 44))"   # Extended PS/2 Mouse 1, row 2
	sleep 2
fi
m0=$(mode)
hh $IN do MenuItem "Focus follows mouse" of Menu 0 of View _mc_mb_ of View \
	focus_mode of Window $iw > /dev/null 2>&1
sleep 2
m1=$(mode)
note "5388 focus mode value: $m0 before, $m1 after"
shot 5388-input
# two folders of our own, so the titles are known
mkdir -p $h/trtest-ffm-a $h/trtest-ffm-b
open $h/trtest-ffm-a > /dev/null 2>&1
sleep 3
open $h/trtest-ffm-b > /dev/null 2>&1
sleep 4
a=$(window_like $TR trtest-ffm-a); b=$(window_like $TR trtest-ffm-b)
note "5388 Tracker windows: a $a, b $b"
[ -z "$a$b" ] && dump_windows $TR 5388
if [ -n "$a" ] && [ -n "$b" ]; then
	hh $TR set Frame of Window $a to "BRect(60,120,360,320)" > /dev/null 2>&1
	hh $TR set Frame of Window $b to "BRect(420,120,900,520)" > /dev/null 2>&1
	sleep 2
	say "click 200 220"              # the first (system) window, raised
	sleep 2
	# over the second one, no click, in small steps
	glide 200 220 600 300 6
	sleep 1
	glide 600 300 660 340 4          # and a little more inside it
	sleep 3
	act=$(hh -o $TR get Active of Window $b 2> /dev/null | head -1)
	note "5388 window a active: '$(hh -o $TR get Active of Window $a 2>&1 | head -1)'"
	note "5388 window b active after the pointer moved over it: '$act'"
	rm -f /tmp/trtest-ffm.png
	# the command line screenshot (Screenshot.cpp, the file #5388 changed);
	# /boot/system/apps/Screenshot is the window program (run 2: no file)
	timeout 30 /bin/screenshot -w -s /tmp/trtest-ffm.png \
		>> "$out/notes.txt" 2>&1
	sz=$(od -An -tu1 -j16 -N8 /tmp/trtest-ffm.png 2> /dev/null | oneline)
	set -- $sz
	if [ -n "$8" ]; then
		pw=$(($3 * 256 + $4)); ph=$(($7 * 256 + $8))
		note "5388 screenshot -w: $pw x $ph (window a 301 wide, b 481)"
		if [ "$act" != true ]; then
			info 5388 "focus follows mouse did not make window b active ($act); screenshot -w took $pw x $ph"
		elif [ $pw -gt 400 ]; then
			pass 5388 "screenshot -w took the window under the pointer ($pw x $ph)"
		else
			fail 5388 "screenshot -w took the clicked window ($pw x $ph)"
		fi
	else
		fail 5388 "screenshot -w saved no picture"
	fi
	shot 5388-two-windows
else
	fail 5388 "the two Tracker windows were not found"
fi
hh $TR quit Window "$b" > /dev/null 2>&1
hh $TR quit Window "$a" > /dev/null 2>&1
# back to the mode from before: the options are 0 (click to focus and
# raise), -1 (click to focus), 1 (focus follows mouse), in that order
case "$m0" in -1) k=1;; 1) k=2;; *) k=0;; esac
hh $IN do MenuItem $k of Menu 0 of View _mc_mb_ of View focus_mode of Window $iw \
	> /dev/null 2>&1
note "5388 focus mode back: $(mode)"
quit_app $IN

note "end $(date)"
timeout 60 /bin/sync; sleep 5
say done
