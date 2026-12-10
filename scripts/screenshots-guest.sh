#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The website and release screenshots, the guest side (docs/SCREENSHOTS.md).
# scripts/qemu-screenshots.py plants this as /boot/home/users/user/shots-run with the
# demo files in /boot/home/users/user/shots-demo, and starts it from the UserBootscript
# after Try R5. This file is the shot list: it sets up every scene with the
# same calls the Settings pages make (r5-effects-test, Deskbar's R5ds and
# sloc messages, hey), then says "shots: shot NAME" on the serial port and
# waits while the host takes the screendump. The screendump is the frame
# buffer itself, 1920 x 1080, so every pixel is exact.
#
# Lines to the host:
#   shots: shot NAME         a screendump to NAME.png
#   shots: key K / keys K L  press a key, or keys together (QEMU qcode names)
#   shots: click X Y         a left click
#   shots: missing WHAT      a program or page is not in this image; skipped
#   shots: done
# Argument: a comma-separated list of groups to run (default: all).

say() { echo "shots: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> /boot/home/users/user/shots-notes.txt; }
DB=application/x-vnd.Be-TSKB
TR=application/x-vnd.Be-TRAK
ST=application/x-vnd.R5OS-Settings
T=r5-effects-test

# A scene is ready when the screen has settled: drawing on the processor
# (Lavapipe in QEMU) needs a moment after a change.
shot() { sleep 5; say "shot $1"; sleep 4; }

# Light and dark of the same scene: NAME-light.png and NAME-dark.png, the
# names the website expects (r5-operating-system.github.io, screenshots/).
both() {
	scene=$1
	$T theme mode light >> /boot/home/users/user/shots-notes.txt 2>&1; sleep 3
	shot "$scene-light"
	$T theme mode dark >> /boot/home/users/user/shots-notes.txt 2>&1; sleep 3
	shot "$scene-dark"
	$T theme mode light >> /boot/home/users/user/shots-notes.txt 2>&1; sleep 2
}

# style STYLE LAYOUT ROUNDED FLOATING, as the Desktop and Deskbar page sends
# it (scripts/deskbar-styles-guest.sh): style 0 R5, 1 Classic; layout 0
# vertical, 1 compact, 2 horizontal.
deskbar() {
	hey -s $DB R5ds with "style=int32($1)" and "layout=int32($2)" \
		and "rounded=bool($3)" and "floating=bool($4)" > /dev/null 2>&1
	sleep 1
}
# deskbar_location: 0 top, 1 bottom, 3 right top
deskbar_at() {
	hey -s $DB sloc with "location=int32($1)" and "expand=bool(true)" \
		> /dev/null 2>&1
	sleep 1
}
deskbar_default() { deskbar 0 0 1 1; deskbar_at 3; }

# start PATH [ARGS]: starts a program, or reports it missing.
start() {
	if [ ! -x "$1" ]; then
		say "missing $1"
		return 1
	fi
	"$@" > /dev/null 2>&1 &
	sleep 8
	return 0
}
# place SIGNATURE LEFT TOP RIGHT BOTTOM: moves window 0 of a program.
place() {
	hey -s "$1" set Frame of Window 0 to "BRect($2,$3,$4,$5)" \
		> /dev/null 2>&1
	sleep 1
}
quit() { hey -s "$1" quit > /dev/null 2>&1; sleep 2; }
page() {
	/boot/system/preferences/Settings --page "$1" > /dev/null 2>&1 &
	sleep 6
	place $ST 360 160 1390 770
}

want() {
	[ -z "$groups" ] && return 0
	case ",$groups," in *",$1,"*) return 0;; esac
	return 1
}

groups=$1
say start

# Wait for the desktop: Deskbar answers once it runs.
n=0
while [ $n -lt 60 ] && ! hey -s $DB get Frame of Window 0 > /dev/null 2>&1
do
	sleep 2; n=$((n + 1))
done
sleep 10

# 1920 x 1080 for every shot; the host refuses a screendump of another size.
screenmode 1920 1080 32 >> /boot/home/users/user/shots-notes.txt 2>&1
sleep 5
note "mode: $(screenmode -s 2>&1 | head -n 1)"
note "themes: $($T theme list 2>&1 | tr '\n' ' ')"
note "decorators: $($T decorator list 2>&1 | tr '\n' ' ')"

# The demo files into this person's own folders (the home may move, so the
# paths come from finddir, not from a fixed /boot/home).
docs=$(finddir B_USER_DOCUMENTS_DIRECTORY 2> /dev/null || echo "$HOME/Documents")
mkdir -p "$docs" "$HOME/Pictures"
cp -r /boot/home/users/user/shots-demo/Documents/. "$docs/" 2> /dev/null
for picture in /boot/system/data/artwork/*.jpg /boot/system/data/artwork/*.png \
		/boot/system/data/backgrounds/*; do
	[ -f "$picture" ] && cp "$picture" "$HOME/Pictures/" 2> /dev/null
done
(cd "$HOME/Pictures" && tar -cf "$docs/Holiday photos.tar" . 2> /dev/null)
note "documents: $(ls "$docs" | tr '\n' ' ')"
note "pictures: $(ls "$HOME/Pictures" | wc -l)"

$T theme "R5 Modern" light >> /boot/home/users/user/shots-notes.txt 2>&1
$T strength balanced >> /boot/home/users/user/shots-notes.txt 2>&1
deskbar_default
sleep 4

# --- The desktop: hero, Deskbar styles, window styles, glass ---------------
if want desktop; then
	page home
	both hero
	both settings
	quit $ST

	page theme
	# Standard floats away from the edges like every R5 Deskbar, with square
	# corners; Round adds the rounded corners.
	deskbar 0 0 0 1; deskbar_at 3; both deskbar-standard
	deskbar 0 0 1 1; deskbar_at 3; both deskbar-round
	deskbar 0 1 1 1; deskbar_at 3; both deskbar-pill
	deskbar 0 2 1 1; deskbar_at 0; both deskbar-bar
	deskbar_default
	both theme
	$T theme "R5" light >> /boot/home/users/user/shots-notes.txt 2>&1; sleep 3
	both windows-r5
	$T theme "R5 Modern" light >> /boot/home/users/user/shots-notes.txt 2>&1; sleep 3
	both windows-modern
	$T theme "Classic (Haiku)" light >> /boot/home/users/user/shots-notes.txt 2>&1
	deskbar 1 0 1 1; deskbar_at 3; sleep 3
	both windows-classic
	$T theme "R5 Modern" light >> /boot/home/users/user/shots-notes.txt 2>&1
	deskbar_default
	quit $ST

	# Glassy: three windows over each other, so shadow and glass show.
	$T strength glassy >> /boot/home/users/user/shots-notes.txt 2>&1
	start /boot/system/apps/Terminal && place application/x-vnd.Haiku-Terminal 300 200 1000 650
	start /boot/system/apps/StyledEdit && place application/x-vnd.Haiku-StyledEdit 620 330 1320 800
	page appearance
	place $ST 860 140 1700 720
	both glassy
	$T strength balanced >> /boot/home/users/user/shots-notes.txt 2>&1
	quit $ST; quit application/x-vnd.Haiku-StyledEdit
	quit application/x-vnd.Haiku-Terminal

	start /boot/system/apps/Terminal && place application/x-vnd.Haiku-Terminal 420 240 1320 780
	both terminal
	quit application/x-vnd.Haiku-Terminal
fi

# --- Graphics: VulkanTeapot, vkQuake2, beside About R5 ---------------------
if want graphics; then
	page about
	place $ST 980 160 1800 800
	for teapot in /boot/system/demos/VulkanTeapot /boot/system/bin/VulkanTeapot; do
		if [ -x "$teapot" ]; then
			"$teapot" > /dev/null 2>&1 &
			sleep 12
			break
		fi
	done
	both vulkan
	hey -s application/x-vnd.R5OS-VulkanTeapot quit > /dev/null 2>&1
	sleep 2

	# vkQuake2 needs the Quake II demo, which the image does not carry: its
	# first start offers to download it (QEMU has internet). The host
	# answers that window ("click" lines); the coordinates are filled in
	# after the first run (docs/SCREENSHOTS.md).
	if start /boot/system/apps/vkQuake2/vkQuake2; then
		both vkquake2-first-start
		hey -s application/x-vnd.R5OS-vkQuake2 quit > /dev/null 2>&1
	fi
	quit $ST
	page about
	both about
	quit $ST
fi

# --- Settings pages -------------------------------------------------------
if want settings; then
	for id in information display power gamecontrollers notifications \
			network wifi bluetooth accounts wallpaper deskbar whatsnew; do
		page $id
		both "settings-$id"
		quit $ST
	done
fi

# --- Programs -------------------------------------------------------------
if want programs; then
	if start /boot/system/apps/Writan "$docs/Letter.odt"; then
		place application/x-vnd.R5-Writan 300 90 1500 1000
		both writan
		quit application/x-vnd.R5-Writan
	fi
	if start /boot/system/apps/Writan "$docs/Newsletter.odt"; then
		place application/x-vnd.R5-Writan 300 90 1500 1000
		both writan-review
		quit application/x-vnd.R5-Writan
	fi

	# Tracker: the documents in the grid, with PDF and picture previews.
	/boot/system/Tracker "$docs" > /dev/null 2>&1 &
	sleep 6
	hey -s $TR set Frame of Window "$(basename "$docs")" \
		to "BRect(360,160,1400,800)" > /dev/null 2>&1
	both tracker
	/boot/system/Tracker "$docs/Holiday photos.tar" > /dev/null 2>&1 &
	sleep 6
	both tracker-archive
	hey -s $TR quit Window "Holiday photos.tar" > /dev/null 2>&1
	hey -s $TR quit Window "$(basename "$docs")" > /dev/null 2>&1
	sleep 2

	# Aomi with the R5 website (QEMU usernet reaches the internet).
	if start /boot/system/apps/Aomi https://r5-operating-system.github.io/; then
		sleep 20
		place application/x-vnd.R5-Aomi 260 80 1660 1000
		both aomi
		quit application/x-vnd.R5-Aomi
	fi
	if start /boot/system/apps/DeviceManager; then
		place application/x-vnd.R5-DeviceManager 400 160 1400 820
		both devicemanager
		quit application/x-vnd.R5-DeviceManager
	fi
	if start /boot/system/apps/MidiMonitor; then
		place application/x-vnd.R5-MidiMonitor 460 200 1400 760
		both midimonitor
		quit application/x-vnd.R5-MidiMonitor
	fi
fi

$T theme "R5 Modern" light >> /boot/home/users/user/shots-notes.txt 2>&1
deskbar_default
say done
