#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #3287 (Haiku #18820: in Terminal, Command+click did not
# open a path that a shell printed with backslash escapes, such as
# "/foo-\[bar\]/baz" from query). Run in WSL, after the image build:
#
#   TRTEST_GUEST=scripts/terminal-3287-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# Two folders are made in the home: "r5-3287-[bar]/baz" and
# "r5-3287-x~y/qux". A Terminal fills its screen with the first path as a
# shell escapes it, one per row, so that any point at the left of the text
# is on it. With Command (the left Alt key) held, a click there must open
# the folder: a Tracker window titled "baz". Then the same for
# "r5-3287-x\~y/qux" and "qux". Real keys and clicks go to the host as
# "hold", "move" and "click" lines on the serial port.

PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
out=/boot/home/users/user/trtest-out
h=/boot/home/users/user
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
result() { say "$*"; note "$*"; }
hh() { /bin/timeout 5 /bin/hey "$@"; }
term=application/x-vnd.Haiku-Terminal
tracker=application/x-vnd.Be-TRAK

# tracker_window TITLE: the index of a Tracker window with that title
tracker_window() {
	c=$(hh -o $tracker count Window 2> /dev/null | head -1)
	case "$c" in ''|*[!0-9]*) return 1;; esac
	i=0
	while [ "$i" -lt "$c" ]; do
		t=$(hh -o $tracker get Title of Window $i 2> /dev/null | head -1)
		if [ "$t" = "$1" ]; then
			echo "$i"
			return 0
		fi
		i=$((i + 1))
	done
	return 1
}

say start
n=0
while [ $n -lt 40 ] && ! hh application/x-vnd.Be-TSKB get Frame of Window 0 > /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 5

rm -rf "$h/r5-3287-[bar]" "$h/r5-3287-x~y" /tmp/r5-3287-next
mkdir -p "$h/r5-3287-[bar]/baz" "$h/r5-3287-x~y/qux"

# The Terminal program: screen A until /tmp/r5-3287-next exists, then B.
cat > /tmp/r5-3287.sh << EOF
#!/bin/sh
fill() {
	printf '\033[2J\033[H'
	i=1
	while [ \$i -le 60 ]; do printf '%s\n' "\$1"; i=\$((i + 1)); done
}
fill '$h/r5-3287-\[bar\]/baz'
while [ ! -e /tmp/r5-3287-next ]; do sleep 1; done
fill '$h/r5-3287-x\~y/qux'
sleep 300
EOF
chmod 755 /tmp/r5-3287.sh
/boot/system/apps/Terminal -t r5-3287 /tmp/r5-3287.sh &
sleep 6

win=""
i=0
while [ $i -lt 8 ]; do
	title=$(hh -o $term get Title of Window $i 2> /dev/null | head -1)
	case "$title" in *r5-3287*) win=$i; break;; esac
	i=$((i + 1))
done
if [ -z "$win" ]; then
	count=$(hh -o $term count Window 2> /dev/null | head -1)
	case "$count" in ''|*[!0-9]*|0) ;; *) win=$((count - 1));; esac
	note "no window titled r5-3287; window count $count, using $win"
fi
frame=""
[ -n "$win" ] && frame=$(hh $term get Frame of Window $win 2> /dev/null \
	| sed -n 's/.*BRect(\([^)]*\)).*/\1/p' | tr -d ',' \
	| sed 's/[a-z]*://g; s/[.][0-9]*//g' | head -1)
set -- $frame
left=$1; top=$2; right=$3; bottom=$4
note "Terminal window $win frame: $frame"
if [ -z "$bottom" ]; then
	result "3287 FAIL no Terminal window"
	say done
	exit 0
fi
# Left of the text, in the middle row: on "/boot/home/..." of the path.
x=$(( left + 40 ))
y=$(( (top + bottom) / 2 ))

# check NAME WHAT: Command+click at (x, y), then a Tracker window NAME
check() {
	say "click $x $y"	# focus, no modifier
	sleep 2
	say "move $x $y"
	sleep 1
	say "hold alt down"
	sleep 1
	say "move $((x + 2)) $y"
	sleep 1
	say "click $((x + 2)) $y"
	sleep 1
	say "hold alt up"
	n=0
	while [ $n -lt 10 ] && ! tracker_window "$1" > /dev/null; do
		sleep 1; n=$((n + 1))
	done
	say "shot 3287-$1"
	sleep 4
	if w=$(tracker_window "$1"); then
		result "3287 PASS Command+click on $2 opens the folder $1"
		hh $tracker quit Window $w > /dev/null 2>&1
	else
		result "3287 FAIL Command+click on $2 opens no Tracker window $1"
	fi
	sleep 2
}

check baz 'r5-3287-\[bar\]/baz'
touch /tmp/r5-3287-next
sleep 3
check qux 'r5-3287-x\~y/qux'

hh $term quit > /dev/null 2>&1
sleep 2
kill -9 $(ps 2> /dev/null | grep '/tmp/r5-3287.sh' | grep -v grep | awk '{print $2}') 2> /dev/null
rm -rf /tmp/r5-3287.sh /tmp/r5-3287-next "$h/r5-3287-[bar]" "$h/r5-3287-x~y"
sync
say done
