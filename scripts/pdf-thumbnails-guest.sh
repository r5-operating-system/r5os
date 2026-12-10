#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The PDF translator in QEMU (docs/design/TRACKER-2027.md, section 4, #4903):
# a folder with test PDFs (scripts/pdf-test-files.py) shows first-page
# thumbnails with the red PDF label, Quick Preview and ShowImage show the
# page, ShowImage turns to page 2 (Cmd+Right), and the broken files crash nothing but,
# at most, the thumbnail helper.
#   py scripts/pdf-test-files.py OUT/pdftest.tar
#   TRTEST_GUEST=scripts/pdf-thumbnails-guest.sh \
#   TRTEST_EXTRA=OUT/pdftest.tar scripts/qemu-tracker-cleanup.py IMAGE OUT

T=application/x-vnd.Be-TRAK
QP=application/x-vnd.R5-QuickPreview
SI=application/x-vnd.Haiku-ShowImage
out=/boot/home/users/user/trtest-out
d=/boot/home/users/user/pdf
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
shot() { sleep 3; say "shot $1"; sleep 3; }
note() { echo "$*" >> "$out/notes.txt"; }
title() {
	t=$(hey $1 get Title of Window 0 2> /dev/null \
		| sed -n 's/.*"result".*: "\(.*\)"$/\1/p' | head -1)
	[ -n "$t" ] && echo "$t" || echo "(no window)"
}
alive() { if hey $1 get Window 0 > /dev/null 2>&1; then echo alive; else echo gone; fi; }
# Quit a program; a program that does not answer (an alert open) is killed
# after 5 seconds, so the checks at the end always run.
stop() {
	hey $2 quit > /dev/null 2>&1 &
	h=$!
	i=0
	while kill -0 $1 2> /dev/null && [ $i -lt 5 ]; do sleep 1; i=$((i + 1)); done
	if kill -0 $1 2> /dev/null; then
		note "$3: quit did not answer in 5 s, killed"
		kill -9 $1 2> /dev/null
	fi
	kill -9 $h 2> /dev/null
	sleep 1
}

say start
n=0
while [ $n -lt 40 ] && ! hey application/x-vnd.Be-TSKB get Frame of \
		Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 15
note "start $(date)"

cd /boot/home/users/user && tar xf /boot/home/users/user/pdftest.tar
mimeset -f $d
for f in $d/*; do note "file: $(basename $f) $(catattr -d BEOS:TYPE $f 2> /dev/null)"; done
note "translator: $(ls -l /boot/system/add-ons/Translators/PDFTranslator 2>&1)"

# ---- the folder: thumbnails with the label ------------------------------
open $d; sleep 6
# A large window, Window > Icon view, then bigger icons (Cmd +), three steps
hey $T set Frame of Window pdf to "BRect(40,40,1000,700)" >> "$out/notes.txt" 2>&1
sleep 2
say "keys alt 1"; sleep 2
for i in 1 2 3; do say "keys alt kp_add"; sleep 2; done
sleep 30
shot pdf-folder
for f in $d/*; do
	s=$(catattr -d Media:Thumbnail $f 2> /dev/null | wc -c)
	note "thumbnail: $(basename $f) attr=$s bytes"
done
note "thumbnailer: $(ps | grep -c '[r]5_thumbnailer') running"

# ---- Quick Preview: the first page -------------------------------------
/boot/system/apps/QuickPreview $d/a-poster.pdf > /dev/null 2>&1 &
p=$!
sleep 8
note "quick preview: $(title $QP)"
shot pdf-quickpreview
stop $p $QP "quick preview"

# ---- ShowImage: page 1, then page 2 ------------------------------------
/boot/system/apps/ShowImage $d/b-two-pages.pdf > /dev/null 2>&1 &
p=$!
sleep 8
note "showimage: $(title $SI)"
shot pdf-showimage-1
# Next page in ShowImage is Cmd+Right (Page Down is not bound)
say "keys alt right"; sleep 5
note "showimage after Cmd+Right: $(title $SI)"
shot pdf-showimage-2
stop $p $SI "showimage"

# ---- the broken files in Quick Preview and ShowImage --------------------
/boot/system/apps/QuickPreview $d/c-broken.pdf > /dev/null 2>&1 &
p=$!
sleep 6
note "quick preview, broken: $(title $QP), $(alive $QP)"
shot pdf-broken-quickpreview
stop $p $QP "quick preview, broken"
/boot/system/apps/ShowImage $d/d-cut.pdf > /dev/null 2>&1 &
p=$!
sleep 6
note "showimage, cut: $(title $SI), $(alive $SI)"
shot pdf-cut-showimage
stop $p $SI "showimage, cut"

note "tracker: $(alive $T)"
r=0
for f in /boot/home/users/user/Desktop/*.report; do
	[ -f "$f" ] || continue
	r=$((r + 1))
	cp "$f" "$out/report-$r.txt"
	note "crash report: $(basename "$f")"
done
note "crash reports: $r"
ls -l $HOME/config/cache/thumbnails >> "$out/notes.txt" 2>&1
# The harness stops QEMU on "done": write the notes to disk first.
sync
say done
