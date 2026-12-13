#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU checks for the Haiku ticket fixes of 13 Dec 2026 (PRs #5363 to
# #5388), the guest side. Run as the signed-in person from the
# UserBootscript, with the host of the tracker tests:
#
#   TRTEST_GUEST=scripts/haiku-fixes-guest.sh \
#   TRTEST_DISKS=D/fat.img:D/exfat.img:D/ntfs.img \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# The three disks are for #5363, made in WSL (dosfstools, exfatprogs,
# ntfs-3g), each a whole-disk file system without a partition table:
#   truncate -s 64M D/fat.img;   mkfs.vfat -F 32 -n TRFAT D/fat.img
#   truncate -s 64M D/exfat.img; mkfs.exfat -L TREXFAT D/exfat.img
#   truncate -s 64M D/ntfs.img;  mkntfs -F -Q -L TRNTFS D/ntfs.img
# Without them #5363 is reported as INFO and skipped.
#
# Every result is one line "trtest: <pr> PASS|FAIL|INFO <what>" on the
# serial port, and the same line in OUT/notes.txt. "trtest: shot <name>"
# asks the host for a screendump about 3 s later; an INFO line says what
# to look at in it. "click", "key" and "keys" lines are pressed by the
# host with QEMU's tablet and keyboard. Try R5 signs in, so sudo takes an
# empty password.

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

# hey -o prints only the value of a number or a string. A named value
# needs its type (which=int32(2)), or hey sends it as a string.
# frame SIGNATURE SPECIFIER...: "left top right bottom" in whole pixels
frame() {
	sig=$1; shift
	hey "$sig" get Frame of "$@" 2> /dev/null \
		| sed -n 's/.*BRect(\([^)]*\)).*/\1/p' | tr -d ',' \
		| sed 's/[a-z]*://g; s/[.][0-9]*//g' | head -1
}
running() { hey -s "$1" count Window > /dev/null 2>&1; }
windows() {
	n=$(hey -o "$1" count Window 2> /dev/null | head -1)
	case "$n" in ''|*[!0-9]*) echo 0;; *) echo "$n";; esac
}
# window SIGNATURE TITLE: the index of the first window with that title
window() {
	c=$(windows "$1"); i=0
	while [ "$i" -lt "$c" ]; do
		t=$(hey -o "$1" get Title of Window $i 2> /dev/null | head -1)
		[ "$t" = "$2" ] && { echo $i; return 0; }
		i=$((i + 1))
	done
	return 1
}
# wait_window SIGNATURE TITLE SECONDS
wait_window() {
	k=0
	while [ $k -lt "$3" ]; do
		window "$1" "$2" && return 0
		sleep 1; k=$((k + 1))
	done
	return 1
}
# answer SIGNATURE WINDOW BUTTON: the message a BAlert button sends. hey
# gets no reply from an alert, so it runs in the background.
answer() {
	hey "$1" 'ALTB' Window "$2" with which="int32($3)" > /dev/null 2>&1 &
	sleep 3
}
quit_app() { hey "$1" quit > /dev/null 2>&1; sleep 2; }
activate() { hey "$1" set Active of Window "${2:-0}" to true > /dev/null 2>&1; sleep 1; }
height() { set -- $1; [ -n "$4" ] && echo $(($4 - $2)) || echo 0; }

SE=application/x-vnd.Haiku-StyledEdit
MP=application/x-vnd.Haiku-MediaPlayer
DC=application/x-vnd.Haiku-DeskCalc
WS=application/x-vnd.Be-WORK
MS=application/x-vnd.Haiku-mount_server
NS=application/x-vnd.Haiku-notification_server
TR=application/x-vnd.Be-TRAK
APPS=/boot/system/apps

say start
n=0
while [ $n -lt 40 ] && ! hey application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"
note "id: $(id)"
shot hf-desktop                      # the host learns the screen size

# ---- #5363 mount question by file system (R5 #4667) ------------------------
if [ -z "$(ls /dev/disk/virtual/virtio 2> /dev/null)" ]; then
	info 5363 "no test disks attached (TRTEST_DISKS), skipped"
else
	note "5363 before: $(df 2>&1 | grep -i 'TR' | oneline)"
	# Mount all, as Tracker's Mount menu does; the administrator prompt
	# on Sign in's screen gets a real Enter (Yes).
	hey $TR 'mntn' > /dev/null 2>&1
	sleep 4
	shot 5363-admin-prompt
	say "key ret"
	asked=0
	wait=40
	while wait_window $MS "Mount warning" $wait > /dev/null; do
		asked=$((asked + 1))
		shot 5363-mount-warning-$asked
		# The mount server takes only real keys and clicks here
		# (r5_admin_guard_alert()). Enter is the default button, Mount
		# read-only.
		say "key ret"
		sleep 3
		wait=15
		[ $asked -ge 4 ] && break
	done
	sleep 5
	for v in TRFAT TREXFAT TRNTFS; do
		if [ -d /$v ] && df /$v 2> /dev/null | grep -q $v; then
			if touch /$v/trtest-w 2> /dev/null; then
				note "5363 /$v mounted read/write"; eval m_$v=rw
				rm -f /$v/trtest-w
			else
				note "5363 /$v mounted read-only"; eval m_$v=ro
			fi
		else
			note "5363 /$v not mounted"; eval m_$v=no
		fi
	done
	[ "$m_TRFAT" = rw ] && pass 5363 "FAT mounted read/write" \
		|| fail 5363 "FAT is $m_TRFAT, want rw"
	[ "$m_TREXFAT" = rw ] && pass 5363 "exFAT mounted read/write" \
		|| fail 5363 "exFAT is $m_TREXFAT, want rw"
	[ "$asked" = 1 ] && pass 5363 "one mount question (NTFS only)" \
		|| fail 5363 "$asked mount questions, want 1 (NTFS only)"
	[ "$m_TRNTFS" = ro ] && pass 5363 "NTFS mounted read-only after the answer" \
		|| fail 5363 "NTFS is $m_TRNTFS, want ro"
	info 5363 "shot 5363-mount-warning-1: the text names Windows (NTFS) and Fast Startup"
fi

# ---- #5365 Deskbar and Tracker in Dutch (R5 #4044) -------------------------
cat=/boot/system/data/locale/catalogs
dk=$(grep -l "Bureaublad tonen" $(find $cat -name nl.catalog) 2> /dev/null | oneline)
tk=$(grep -l "Koppelen" $(find $cat -name nl.catalog) 2> /dev/null | oneline)
note "5365 catalogs: Bureaublad tonen in [$dk], Koppelen in [$tk]"
case "$dk" in *x-vnd.Be-TSKB*) pass 5365 "Deskbar nl.catalog has the Dutch menu";;
	*) fail 5365 "no Deskbar nl.catalog with 'Bureaublad tonen'";; esac
[ -n "$tk" ] && pass 5365 "a Tracker nl.catalog has 'Koppelen'" \
	|| fail 5365 "no nl.catalog with 'Koppelen'"
info 5365 "by hand: Settings > Language Nederlands, then the Deskbar menu is Dutch"

# ---- #5369 pkgman lists the changes sorted (R5 #3722) ----------------------
# #5367 needs a package whose newer version conflicts in a repository:
# only a network smoke test here.
echo no > /tmp/trtest-no
pk=/tmp/trtest-pk
for p in zz mm aa; do
	mkdir -p $pk/$p
	cat > $pk/$p/.PackageInfo << EOF
name			trtest_$p
version			1.0-1
architecture	any
summary			"QEMU check package $p"
description		"A package for the pkgman list check."
packager		"R5 test <test@example.invalid>"
vendor			"R5 test"
licenses		{ "MIT" }
copyrights		{ "2026 R5 Operating System Contributors" }
provides		{ trtest_$p = 1.0-1 }
EOF
	package create -C $pk/$p $pk/trtest_$p-1.0-1-any.hpkg >> "$out/notes.txt" 2>&1
done
echo "" | sudo -S sh -c "pkgman install $pk/trtest_zz-1.0-1-any.hpkg \
	$pk/trtest_aa-1.0-1-any.hpkg $pk/trtest_mm-1.0-1-any.hpkg \
	< /tmp/trtest-no" > $pk/install.txt 2>&1
note "5369 pkgman install, answered no:"
cat $pk/install.txt >> "$out/notes.txt"
grep "install package trtest_" $pk/install.txt | sed 's/^ *//' > $pk/got.txt
sort $pk/got.txt > $pk/sorted.txt
if [ "$(wc -l < $pk/got.txt)" -eq 3 ] && cmp -s $pk/got.txt $pk/sorted.txt; then
	pass 5369 "install lines sorted: $(cut -d' ' -f3 $pk/got.txt | oneline)"
else
	fail 5369 "install lines: $(cut -d' ' -f3 $pk/got.txt | oneline)"
fi

echo "" | sudo -S sh -c "pkgman update bash < /tmp/trtest-no" \
	> $pk/update.txt 2>&1
note "5367 pkgman update bash, answered no:"
cat $pk/update.txt >> "$out/notes.txt"
info 5367 "network smoke test, pkgman update bash: $(tail -n 2 $pk/update.txt | oneline)"
info 5367 "the conflict case needs a repository with a conflicting update (by hand)"

# ---- #5373 StyledEdit Recover keeps the permissions (R5 #3733) -------------
f=$h/trtest-perm.sh
printf 'echo hi\n' > $f
chmod 750 $f
$APPS/StyledEdit $f > /dev/null 2>&1 &
sleep 6
rm $f
if wait_window $SE Alert 15 > /dev/null; then
	i=$(window $SE Alert)
	shot 5373-recover-alert
	answer $SE "$i" 0                    # Recover
	sleep 2
	mode=$(stat -c %a $f 2> /dev/null)
	[ "$mode" = 750 ] && pass 5373 "recovered file keeps mode 750" \
		|| fail 5373 "recovered file has mode '$mode', want 750"
	[ "$(sh $f 2> /dev/null)" = hi ] && pass 5373 "recovered file has its text" \
		|| fail 5373 "recovered file text: $(cat $f 2>&1 | oneline)"
else
	fail 5373 "no Recover alert after the file was removed"
	shot 5373-no-alert
fi
quit_app $SE

# ---- #5383 StyledEdit line number with wrapped lines (R5 #3710) ------------
w=$h/trtest-wrap.txt
{ i=0; while [ $i -lt 40 ]; do printf 'xxxxxxxxxx'; i=$((i + 1)); done
	printf '\nsecond\nthird\n'; } > $w
$APPS/StyledEdit $w > /dev/null 2>&1 &
sleep 6
hey $SE set Frame of Window 0 to "BRect(150,150,450,450)" > /dev/null 2>&1
sleep 1
# the caret at the start of "third": offset 400 + 1 + 7
hey $SE 'UPls' Window 0 with "be:selection_offset=int32(408)" \
	and "be:selection_length=int32(0)" > /dev/null 2>&1
activate $SE
shot 5383-wrapped
info 5383 "shot 5383-wrapped: the first line wraps; the status bar says line 3 (not more)"
quit_app $SE

# ---- #5374 MediaPlayer quits after "Nothing to Play" (R5 #812) -------------
t=$h/trtest-notmedia.txt
echo "not a media file" > $t
quit_app $MP
$APPS/MediaPlayer $t > /dev/null 2>&1 &
if wait_window $MP "Nothing to Play" 20 > /dev/null; then
	shot 5374-nothing-to-play
	answer $MP "$(window $MP "Nothing to Play")" 0
	sleep 5
	running $MP && fail 5374 "MediaPlayer still runs after OK (hidden window)" \
		|| pass 5374 "MediaPlayer quit after OK"
else
	fail 5374 "no 'Nothing to Play' alert"
fi
quit_app $MP
# with its window open, the same alert leaves MediaPlayer open
$APPS/MediaPlayer > /dev/null 2>&1 &
sleep 6
$APPS/MediaPlayer $t > /dev/null 2>&1 &
if wait_window $MP "Nothing to Play" 20 > /dev/null; then
	answer $MP "$(window $MP "Nothing to Play")" 0
	sleep 4
	c=$(windows $MP)
	running $MP && [ "$c" -ge 1 ] \
		&& pass 5374 "with its window open MediaPlayer stays ($c windows)" \
		|| fail 5374 "with its window open MediaPlayer did not stay"
else
	info 5374 "no alert for a file sent to the running MediaPlayer"
fi
quit_app $MP

# ---- #5387 notification click without an empty refs message (R5 #3009) -----
# one second of 8 kHz 8-bit silence
mkdir -p $h/Desktop
wav=$h/Desktop/trtest.wav
{ printf 'RIFF\144\037\000\000WAVEfmt \020\000\000\000\001\000\001\000'
	printf '\100\037\000\000\100\037\000\000\001\000\010\000data\100\037\000\000'
	head -c 8000 /dev/zero | tr '\000' '\200'; } > $wav
notify --group "Test notify" --title "Movie file" --timeout 30 \
	--onClickFile $wav "Click me to open!" > /dev/null 2>&1
sleep 3
shot 5387-notification
nf=$(frame $NS Window 0)
note "5387 notification window: $nf"
if [ -n "$nf" ]; then
	set -- $nf
	say "click $(($1 + 40)) $((($2 + $4) / 2))"
	k=0; bad=no
	while [ $k -lt 12 ]; do
		window $MP "Nothing to Play" > /dev/null && { bad=yes; break; }
		sleep 1; k=$((k + 1))
	done
	shot 5387-after-click
	if [ $bad = yes ]; then
		fail 5387 "'Nothing to Play' after the click"
		answer $MP "$(window $MP "Nothing to Play")" 0
	elif running $MP; then
		pass 5387 "MediaPlayer opened the file, no 'Nothing to Play'"
	else
		fail 5387 "MediaPlayer did not start from the click"
	fi
else
	fail 5387 "no notification window"
fi
quit_app $MP

# ---- #5375 DeskCalc keeps the key size per mode (R5 #2978) -----------------
$APPS/DeskCalc > /dev/null 2>&1 &
sleep 6
calc_mode() { activate $DC; say "keys alt $1"; sleep 3; height "$(frame $DC Window 0)"; }
hb=$(calc_mode 1)
hs=$(calc_mode 2)
shot 5375-scientific
hb2=$(calc_mode 1)
calc_mode 0 > /dev/null
hb3=$(calc_mode 1)
shot 5375-basic-again
note "5375 heights: basic $hb, scientific $hs, basic $hb2, compact then basic $hb3"
near() { d=$(($1 - $2)); [ $d -ge -2 ] && [ $d -le 2 ]; }
[ "$hb" -gt 0 ] && [ $((hs * 2)) -gt $((hb * 3)) ] \
	&& pass 5375 "Scientific grows the window ($hb to $hs)" \
	|| fail 5375 "Scientific height $hs, Basic $hb (want about twice)"
near "$hb2" "$hb" && near "$hb3" "$hb" \
	&& pass 5375 "Basic returns to its size ($hb2, $hb3)" \
	|| fail 5375 "Basic heights $hb, $hb2, $hb3 differ"
info 5375 "shots 5375-*: the keys fill the window, no gap, no squashed keys"
quit_app $DC

# ---- #5384 Workspaces -i while Workspaces runs (R5 #3856) ------------------
quit_app $WS
i1=$($APPS/Workspaces -i 2>&1 | oneline)
$APPS/Workspaces > /dev/null 2>&1 &
sleep 5
i2=$($APPS/Workspaces -i 2>&1 | oneline)
sleep 1
note "5384 not running: '$i1'; running: '$i2'"
case "$i1" in *x*) pass 5384 "-i without Workspaces: $i1";;
	*) fail 5384 "-i without Workspaces printed '$i1'";; esac
[ -n "$i2" ] && [ "$i2" = "$i1" ] && pass 5384 "-i with Workspaces running: $i2" \
	|| fail 5384 "-i with Workspaces running printed '$i2'"
[ "$(windows $WS)" -ge 1 ] && pass 5384 "Workspaces window still open" \
	|| fail 5384 "Workspaces window gone after -i"
quit_app $WS

# ---- #5371 team monitor and the system font (R5 #3785) ---------------------
say "keys ctrl alt delete"
sleep 3
shot 5371-team-monitor
say "key esc"
sleep 2
info 5371 "by hand: Settings > Appearance > Fonts, plain 18, Ctrl+Alt+Del: bigger rows, icons and window"

# ---- Not automated: a real mouse drag, a pointer focus mode or typing ------
info 5377 "by hand: FileTypes, a type's rule emptied and Enter gives no alert and removes META:sniffer_rule"
info 5380 "by hand: FileTypes on an app, typing in Short description enables File > Save at once"
info 5381 "by hand: Backgrounds, a small picture Center then Manual: X/Y keep the centered place"
info 5385 "by hand: CharacterMap, press a top-row character, drag straight up and over StyledEdit"
info 5386 "by hand: MediaPlayer, drag a file slowly over the seek bar: no time tooltip"
info 5388 "by hand: Input focus follows mouse, sleep 5; screenshot -w -s, hover the second window"

note "end $(date)"
sync; sleep 5
say done
