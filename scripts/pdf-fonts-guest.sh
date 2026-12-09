#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
#
# Guest side of the Save as PDF font test. The host plants this as
# /boot/home/users/user/pdffonts and starts it from the UserBootscript.
# "shot NAME" asks for a screendump. "key NAME" asks for a key.

say() { echo "pdffont: $*" > /dev/dprintf 2> /dev/null; echo "$*"; }
shot() { sleep "${2:-2}"; say "shot $1"; sleep 2; }
key() { say "key $1"; sleep 3; }

sleep 8
say start
chmod 755 /boot/home/users/user/pdf-font-page
say "mode $(ls -l /boot/home/users/user/pdf-font-page)"

cat > /boot/home/users/user/Scripts.txt << 'EOF'
Manrope
Latin: The quick brown fox jumps over the lazy dog.
Greek: αβγδε Ω
Cyrillic: Я журавль
Arabic: العربية
Japanese: あ日本語
EOF

/boot/system/apps/StyledEdit /boot/home/users/user/Scripts.txt > /boot/home/users/user/stylededit.txt 2>&1 &
i=0
while [ "$i" -lt 30 ]; do
	if hey -s application/x-vnd.Haiku-StyledEdit get Title of Window 0 \
		> /dev/null 2>&1; then
		break
	fi
	sleep 1
	i=$((i + 1))
done
shot stylededit 4
say stylededit-shown

/boot/home/users/user/pdf-font-page > /boot/home/users/user/pdf-font-page.txt 2>&1 &
i=0
while [ ! -f /boot/home/users/user/pdf-font-ready ] && [ "$i" -lt 40 ]; do
	sleep 1
	i=$((i + 1))
done
shot page 2
touch /boot/home/users/user/pdf-font-go
sleep 3
shot pagesetup 1
# Confirm the first Print setup with Enter (no 'cwok' workaround).
key ret
sleep 3
shot pagejob 1
i=0
while [ ! -f /boot/home/users/user/pdf-font-done ] && [ "$i" -lt 180 ]; do
	sleep 1
	i=$((i + 1))
done
# Also confirm Print setup with a mouse click on OK from StyledEdit.
say "click 150 150"
sleep 1
key altp
sleep 3
shot stylededit_setup 1
say "click 300 261"
sleep 3
shot stylededit_after 1
i=0
while [ ! -f "/boot/home/users/user/Documents/Scripts.txt.pdf" ] && [ "$i" -lt 60 ]; do
	sleep 1
	i=$((i + 1))
done
sync
sleep 2
say done
