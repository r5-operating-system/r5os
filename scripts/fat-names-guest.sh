#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# FAT names in QEMU, the guest side, as the signed-in person (#4949, #4950):
# names that start with a dot, renames to and from them, a case-only rename,
# a delete and a create in other case with every case variant opened before
# and after, a trailing dot, then a remount and a listing. Each check writes
# "PASS" or "FAIL" to trtest-out/notes.txt. The FAT disk comes from
# scripts/fat-names-root.sh.
#   TRTEST_GUEST=scripts/fat-names-guest.sh \
#   TRTEST_ROOT=scripts/fat-names-root.sh TRTEST_EXTRA=/path/to/fatrn \
#   scripts/qemu-tracker-cleanup.py IMAGE OUT

out=/boot/home/users/user/trtest-out
m=/boot/home/users/user/mnt
# rename(2) without GNU mv's own same-file check (scripts/fat-rename.c),
# planted with TRTEST_EXTRA
rn=/boot/home/users/user/fatrn
chmod +x $rn
f=$m/fat
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
pass=0
fail=0
check() {
	# check <description> <command...>: the command must succeed
	what=$1; shift
	if "$@" > /dev/null 2>> "$out/errors.txt"; then
		note "PASS $what"; pass=$((pass + 1))
	else
		note "FAIL $what"; fail=$((fail + 1))
	fi
}
refuse() {
	# refuse <description> <command...>: the command must fail
	what=$1; shift
	if "$@" > /dev/null 2>> "$out/errors.txt"; then
		note "FAIL $what"; fail=$((fail + 1))
	else
		note "PASS $what"; pass=$((pass + 1))
	fi
}
gone() { [ ! -e "$1" ]; }
holds() { [ "$(cat "$1" 2> /dev/null)" = "$2" ]; }
listed() { ls -a "$1" | grep -qx -- "$2"; }
unlisted() { ! ls -a "$1" | grep -qix -- "$2"; }
ask() {
	rm -f $m/answer
	echo "$1" > $m/request
	k=0
	while [ $k -lt 60 ] && [ ! -f $m/answer ]; do sleep 1; k=$((k + 1)); done
	cat $m/answer 2> /dev/null || echo "no answer"
}

say start
k=0
while [ $k -lt 300 ] && ! grep -q "^fat " $m/ready 2> /dev/null; do
	sleep 1; k=$((k + 1))
done
note "start $(date)"
note "id: $(id)"
note "disk: $(cat $m/ready 2> /dev/null)"
grep -q "^fat ok" $m/ready 2> /dev/null || { note "FAIL no FAT disk"; say done; exit 1; }

for d in "$f" "$f/sub"; do
	[ "$d" = "$f/sub" ] && check "mkdir sub" mkdir "$f/sub"
	note "--- in $d"

	# #4949: names that start with a dot
	check "touch .dotfile" touch "$d/.dotfile"
	check "touch .DS_Store" touch "$d/.DS_Store"
	check "mkdir .Trashes" mkdir "$d/.Trashes"
	check "mkdir .dotdir" mkdir "$d/.dotdir"
	check "write .hidden" sh -c "echo hidden > '$d/.hidden'"
	check ".hidden holds its text" holds "$d/.hidden" hidden
	check "a file in .dotdir" touch "$d/.dotdir/inside"
	check "listed .dotfile" listed "$d" .dotfile
	check "listed .DS_Store" listed "$d" .DS_Store
	check "listed .Trashes" listed "$d" .Trashes
	check ".Trashes is a folder" test -d "$d/.Trashes"
	refuse "mkdir ... (only dots)" mkdir "$d/..."
	refuse "touch ... (only dots)" touch "$d/..."
	check "touch ..x" touch "$d/..x"
	check "touch .x.tmp" touch "$d/.x.tmp"

	# renames to and from names that start with a dot
	check "write plain.txt" sh -c "echo plain > '$d/plain.txt'"
	check "mv plain.txt .renamed" mv "$d/plain.txt" "$d/.renamed"
	check ".renamed holds plain" holds "$d/.renamed" plain
	check "plain.txt gone" gone "$d/plain.txt"
	check "mv .renamed back.txt" mv "$d/.renamed" "$d/back.txt"
	check ".renamed gone" gone "$d/.renamed"
	check "back.txt holds plain" holds "$d/back.txt" plain
	check "mv .dotdir .dotdir2" mv "$d/.dotdir" "$d/.dotdir2"
	check ".dotdir2/inside" test -e "$d/.dotdir2/inside"
	check "rename .dotfile .DotFile (case only)" $rn "$d/.dotfile" "$d/.DotFile"
	check "listed .DotFile" listed "$d" .DotFile
	check "not listed .dotfile" sh -c "! ls -a '$d' | grep -qx .dotfile"

	# #4950: a case-only rename; every variant opened before and after
	check "write Trip 1.jpg" sh -c "echo trip > '$d/Trip 1.jpg'"
	for v in "Trip 1.jpg" "trip 1.jpg" "TRIP 1.JPG"; do
		check "before: open $v" holds "$d/$v" trip
	done
	check "rename Trip 1.jpg -> trip 1.jpg (case only)" $rn "$d/Trip 1.jpg" "$d/trip 1.jpg"
	check "listed trip 1.jpg" listed "$d" "trip 1.jpg"
	check "not listed Trip 1.jpg" sh -c "! ls -a '$d' | grep -qx 'Trip 1.jpg'"
	for v in "Trip 1.jpg" "trip 1.jpg" "TRIP 1.JPG"; do
		check "after case rename: open $v" holds "$d/$v" trip
	done
	check "mv trip 1.jpg -> other.jpg" mv "$d/trip 1.jpg" "$d/other.jpg"
	for v in "Trip 1.jpg" "trip 1.jpg" "TRIP 1.JPG"; do
		check "after rename away: $v gone" gone "$d/$v"
	done
	check "other.jpg holds trip" holds "$d/other.jpg" trip
	check "create Trip 1.jpg again" sh -c "echo new > '$d/Trip 1.jpg'"
	check "trip 1.jpg is the new file" holds "$d/trip 1.jpg" new

	# #4950: delete, then create again in other case
	check "write Report.txt" sh -c "echo one > '$d/Report.txt'"
	for v in Report.txt report.txt REPORT.TXT; do
		check "before delete: open $v" holds "$d/$v" one
	done
	check "rm Report.txt" rm "$d/Report.txt"
	for v in Report.txt report.txt REPORT.TXT rEPORT.txt; do
		check "after delete: $v gone" gone "$d/$v"
	done
	check "create rEPORT.txt" sh -c "echo two > '$d/rEPORT.txt'"
	check "listed rEPORT.txt" listed "$d" rEPORT.txt
	for v in Report.txt report.txt REPORT.TXT rEPORT.txt; do
		check "after create: open $v" holds "$d/$v" two
	done
	check "rm report.txt (other case than stored)" rm "$d/report.txt"
	for v in Report.txt report.txt REPORT.TXT rEPORT.txt; do
		check "after second delete: $v gone" gone "$d/$v"
	done
	check "unlisted report.txt" unlisted "$d" report.txt

	# the same for a folder
	check "mkdir Photos" mkdir "$d/Photos"
	check "open photos" test -d "$d/photos"
	check "open PHOTOS" test -d "$d/PHOTOS"
	check "rmdir PHOTOS (other case than stored)" rmdir "$d/PHOTOS"
	for v in Photos photos PHOTOS; do
		check "after rmdir: $v gone" gone "$d/$v"
	done
	check "mkdir pHOTOS" mkdir "$d/pHOTOS"
	check "listed pHOTOS" listed "$d" pHOTOS
	check "open Photos" test -d "$d/Photos"

	# a trailing dot is dropped, as on Windows
	check "write trail." sh -c "echo t > '$d/trail.'"
	check "listed trail" listed "$d" trail
	check "open trail." holds "$d/trail." t
	check "rm trail" rm "$d/trail"
	check "trail. gone" gone "$d/trail."
	check "trail gone" gone "$d/trail"
done

note "--- before remount"
ls -la "$f" "$f/sub" >> "$out/notes.txt" 2>&1
note "remount: $(ask remount)"
note "--- after remount"
ls -la "$f" "$f/sub" >> "$out/notes.txt" 2>&1
for d in "$f" "$f/sub"; do
	for n in .DS_Store .Trashes .DotFile .dotdir2 .hidden ..x .x.tmp back.txt \
			other.jpg "Trip 1.jpg" pHOTOS; do
		check "after remount: listed $d/$n" listed "$d" "$n"
	done
	check "after remount: .dotdir2/inside" test -e "$d/.dotdir2/inside"
	check "after remount: .hidden holds its text" holds "$d/.hidden" hidden
	check "after remount: TRIP 1.JPG holds new" holds "$d/TRIP 1.JPG" new
	check "after remount: report.txt gone" gone "$d/report.txt"
	check "after remount: Photos is pHOTOS" test -d "$d/Photos"
done

note "unmount: $(ask unmount)"
note "result: $pass passed, $fail failed"
sync
say done
