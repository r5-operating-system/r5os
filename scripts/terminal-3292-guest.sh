#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #3292 (Haiku #18834: Terminal crashed in
# BasicTerminalBuffer::FindWord() when Command was held over the text while
# a program like top ran). Run in WSL, after the image build:
#
#   TRTEST_GUEST=scripts/terminal-3292-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# A Terminal prints 300 lines, the view is scrolled three pages up into
# the history (Shift+Page Up), and then the program switches to the
# alternate screen, which has no history, while the view stays scrolled.
# With Command (the left Alt key) held, the pointer moves over the text:
# Terminal looks for a link under it, and FindWord() read a line above
# the alternate screen. PASS when Terminal still answers afterwards.
# Real keys and the pointer go to the host as "keys", "hold" and "move"
# lines on the serial port; "shot NAME" asks for a screendump.

PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
result() { say "$*"; note "$*"; }
hh() { /bin/timeout 5 /bin/hey "$@"; }
term=application/x-vnd.Haiku-Terminal

say start
n=0
while [ $n -lt 40 ] && ! hh application/x-vnd.Be-TSKB get Frame of Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 5

# The program: 300 lines, 15 s to scroll up, then the alternate screen.
cat > /tmp/r5-3292.sh << 'EOF'
#!/bin/sh
i=1
while [ $i -le 300 ]; do echo "line $i of the history"; i=$((i + 1)); done
sleep 15
printf '\033[?1049h\033[2J\033[Halternate screen, like top\n'
sleep 90
EOF
chmod 755 /tmp/r5-3292.sh
/boot/system/apps/Terminal -t r5-3292 /tmp/r5-3292.sh &
sleep 6

# The Terminal window: "left top right bottom" on the screen.
win=""
i=0
while [ $i -lt 8 ]; do
	title=$(hh -o $term get Title of Window $i 2> /dev/null | head -1)
	case "$title" in *r5-3292*) win=$i; break;; esac
	i=$((i + 1))
done
if [ -z "$win" ]; then
	# Terminal's own title format can replace -t: take its newest window.
	count=$(hh -o $term count Window 2> /dev/null | head -1)
	case "$count" in ''|*[!0-9]*|0) ;; *) win=$((count - 1));; esac
	note "no window titled r5-3292; window count $count, using $win"
fi
if [ -z "$win" ]; then
	result "3292 FAIL no Terminal window"
	say done
	exit 0
fi
frame=$(hh $term get Frame of Window $win 2> /dev/null \
	| sed -n 's/.*BRect(\([^)]*\)).*/\1/p' | tr -d ',' \
	| sed 's/[a-z]*://g; s/[.][0-9]*//g' | head -1)
set -- $frame
left=$1; top=$2; right=$3; bottom=$4
note "Terminal window $win frame: $frame"
if [ -z "$bottom" ]; then
	result "3292 FAIL no frame for the Terminal window"
	say done
	exit 0
fi
cx=$(( (left + right) / 2 ))
cy=$(( (top + bottom) / 2 ))

# Focus by a click in the text, then three pages up into the history.
say "click $cx $cy"
sleep 2
for p in 1 2 3; do
	say "keys shift pgup"
	sleep 1
done
sleep 2
say "shot 3292-scrolled"
sleep 18	# the program is on the alternate screen now
say "shot 3292-alternate"
sleep 4

# Command over the text: Terminal looks for a link under the pointer.
say "hold alt down"
sleep 1
for f in 2 3 4 5; do
	y=$(( top + (bottom - top) * f / 6 ))
	for x in $(( left + 40 )) $cx $(( right - 60 )); do
		say "move $x $y"
		sleep 1
	done
done
say "hold alt up"
sleep 3
say "shot 3292-after"
sleep 4

if hh $term get Title of Window $win > /dev/null 2>&1; then
	result "3292 PASS Terminal still answers after Command over the alternate screen"
else
	result "3292 FAIL Terminal does not answer after Command over the alternate screen (crash?)"
fi
hh $term quit > /dev/null 2>&1
sleep 2
kill -9 $(ps 2> /dev/null | grep '/tmp/r5-3292.sh' | grep -v grep | awk '{print $2}') 2> /dev/null
rm -f /tmp/r5-3292.sh
sync
say done
