#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The website and release screenshots, the guest side (docs/SCREENSHOTS.md).
# scripts/qemu-screenshots.py plants this as /boot/home/users/user/shots-run
# with the demo files in /boot/home/users/user/shots-demo. It runs twice in
# a boot:
#
#   shots-run --root installer|session [GROUPS]
#       as root, from a launch job, before Sign in. On "installer" (the
#       first, separate boot) it chooses Install R5 on the welcome screen and
#       installs onto the empty second disk, taking every step. On "session"
#       it takes the welcome screen and Sign in, then signs in (Try R5).
#   shots-run [GROUPS]
#       as the person, from the UserBootscript after Sign in: the desktop
#       scenes.
#
# Every scene is set up with the calls the Settings pages make
# (r5-effects-test, Deskbar's R5ds and sloc messages, hey). Before a shot the
# list of visible windows is checked against the windows the scene expects;
# then "shots: shot NAME" on the serial port, and the host takes the
# screendump (the frame buffer itself, 1920 x 1080). Each scene closes what
# it opened, and "tidy" closes whatever is left over.
#
# Lines to the host:
#   shots: shot NAME         a screendump to NAME.png
#   shots: key K / keys K L  press a key, or keys together (QEMU qcode names)
#   shots: type TEXT         type TEXT (letters, digits, space, - . _)
#   shots: click X Y         a left click
#   shots: expect NAME E;..  the windows shot NAME should show
#   shots: extra NAME SIG T  a visible window that does not belong to NAME
#   shots: absent NAME E     an expected window that is not there
#   shots: tidy SIG TITLE    a left-over window that was closed
#   shots: missing WHAT      a program or page is not in this image; skipped
#   shots: root / start / installed / done
# GROUPS: a comma-separated list (default: all): welcome, installer,
# desktop, graphics, settings, programs.

PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH

say() { echo "shots: $*" > /dev/dprintf 2> /dev/null; }
NOTES=/boot/home/users/user/shots-notes.txt
note() { echo "$*" >> "$NOTES" 2> /dev/null; }
DB=application/x-vnd.Be-TSKB
TR=application/x-vnd.Be-TRAK
ST=application/x-vnd.R5OS-Settings
LOGIN=application/x-vnd.Haiku-Login
WELCOME=application/x-vnd.Haiku-FirstBootPrompt
INSTALLER=application/x-vnd.Haiku-Installer
TEAPOT=application/x-vnd.R5OS-VulkanTeapot
Q2=application/x-vnd.R5OS-vkQuake2
SHOWIMAGE=application/x-vnd.Haiku-ShowImage
WRITAN=application/x-vnd.R5-Writan
TERMINAL=application/x-vnd.Haiku-Terminal
EXPANDER=application/x-vnd.Haiku-Expander
# The welcome screen and the installer share this title (kInstallPanelTitle,
# distro/rest/src/apps/installer/InstallViews.h); their backdrop is
# "backdrop" (InstallBackdrop).
PANEL="R5 Operating System"
T=r5-effects-test

# hey waits for a reply; a program that hangs must not stop the list.
if command -v timeout > /dev/null 2>&1; then
	HEY() { timeout 10 hey "$@"; }
else
	HEY() { hey "$@"; }
fi

# The installer's own messages (distro/rest/src/apps/installer/
# InstallWindow.cpp and EraseAlert.cpp), sent with hey like a click on the
# button: Next (kMsgNext), the backup tick (kMsgBackupTicked), and the
# erase alert's consent (kMsgConsent) and Erase (kMsgErase). The welcome
# screen's Next is MSG_WELCOME_NEXT (BootPromptWindow.h).
MSG_INSTALL_NEXT=r5nx
MSG_BACKUP_TICKED=r5bt
MSG_ERASE_CONSENT=r5EC
MSG_ERASE=r5EE
MSG_WELCOME_NEXT=r5wn

# Only if hey cannot choose Install R5: a click on its card. The welcome
# panel is 800 x 580 at a 12 point font (install_px(), BootPromptWindow.cpp),
# centred with its tab on 1920 x 1080 (install_place_panel()): content from
# about (560, 261). The header is 76 high (InstallHeader: insets 22 and 10
# around the 52 pebble, less its 4 margin), the cards start 24 under it, 250
# high, two of (800 - 2 * 28 - 16) / 2 = 364 wide. The lead confirms these
# in the first run.
WELCOME_INSTALL_CARD_X=1150
WELCOME_INSTALL_CARD_Y=486
# The account the installer makes on the empty second disk. The disk is
# thrown away after the run; the password only shows as dots.
INSTALL_NAME="Alex Morgan"
INSTALL_PASSWORD="Spring-market-14"


# --- The window check -------------------------------------------------------

# windows: one line per visible window, "TEAM|SIGNATURE|PATH|TITLE".
windows() {
	roster -t 2> /dev/null | sed -n -E \
		's/^ *([0-9]+) (.*[^ ]) +[0-9]+ +[0-9a-f]+ \((.*)\)$/\1|\3|\2/p' |
	while IFS='|' read -r team sig path; do
		count=$(HEY -o "$team" count Window 2> /dev/null)
		case "$count" in ''|*[!0-9]*) continue;; esac
		i=0
		while [ $i -lt "$count" ]; do
			if [ "$(HEY -o "$team" get Hidden of Window $i 2> /dev/null)" \
					= false ]; then
				title=$(HEY -o "$team" get Title of Window $i 2> /dev/null)
				echo "$team|$sig|$path|$title"
			fi
			i=$((i + 1))
		done
	done
}

# Windows that belong to every shot: Deskbar (also the installer's pill),
# Tracker's desktop, Sign in's own desktop (hidden behind the person's) and
# the system servers.
base_window() {
	case "$3" in /boot/system/servers/*) return 0;; esac
	case "$1" in
		"$DB"|"$LOGIN") return 0;;
		"$TR") [ "$2" = Desktop ] && return 0;;
	esac
	return 1
}

# matches ENTRY SIG TITLE: ENTRY is "SIG" or "SIG=TITLE" (TITLE a pattern).
matches() {
	case "$1" in
		*=*) esig=${1%%=*}; etitle=${1#*=};;
		*) esig=$1; etitle='*';;
	esac
	[ "$2" = "$esig" ] || return 1
	case "$3" in $etitle) return 0;; esac
	return 1
}

# expect ENTRY...: the windows the next shots show, besides base_window().
EXPECT=""
expect() {
	EXPECT=""
	for entry in "$@"; do
		EXPECT="$EXPECT$entry;"
	done
}

expected() {
	echo "$EXPECT" | tr ';' '\n' | while read -r entry; do
		[ -n "$entry" ] && matches "$entry" "$1" "$2" && echo yes && break
	done
}

# check NAME: tells the host which windows NAME should show, and every
# visible window that does not belong to it, or that is missing.
check() {
	list=$(windows)
	note "windows $1: $(echo "$list" | cut -d'|' -f2,4 | tr '\n' ';')"
	say "expect $1 $EXPECT"
	echo "$list" | while IFS='|' read -r team sig path title; do
		[ -z "$team" ] && continue
		base_window "$sig" "$title" "$path" && continue
		[ -n "$(expected "$sig" "$title")" ] && continue
		say "extra $1 $sig $title"
	done
	echo "$EXPECT" | tr ';' '\n' | while read -r entry; do
		[ -z "$entry" ] && continue
		found=$(echo "$list" | while IFS='|' read -r team sig path title; do
			[ -n "$team" ] && matches "$entry" "$sig" "$title" \
				&& echo yes && break
		done)
		[ -z "$found" ] && say "absent $1 $entry"
	done
}

# tidy: closes every visible window that is not a base window: a scene's
# left-overs (Expander, an alert, a second Tracker window).
tidy() {
	windows | while IFS='|' read -r team sig path title; do
		[ -z "$team" ] && continue
		base_window "$sig" "$title" "$path" && continue
		if [ "$sig" = "$TR" ]; then
			HEY -s "$TR" quit Window "$title" > /dev/null 2>&1
		else
			HEY -s "$team" quit > /dev/null 2>&1
		fi
		note "tidy: closed $sig \"$title\""
		say "tidy $sig $title"
	done
	sleep 2
}


# --- Shots ------------------------------------------------------------------

# A scene is ready when the screen has settled: drawing on the processor
# (Lavapipe in QEMU) needs a moment after a change.
shot() { sleep 5; check "$1"; say "shot $1"; sleep 4; }

# Light and dark of the same scene: NAME-light.png and NAME-dark.png, the
# names the website expects (r5-operating-system.github.io, screenshots/).
# Before Sign in, as root, r5-effects-test changes the desktop that is shown:
# Sign in.
both() {
	scene=$1
	$T theme mode light >> "$NOTES" 2>&1; sleep 3
	shot "$scene-light"
	$T theme mode dark >> "$NOTES" 2>&1; sleep 3
	shot "$scene-dark"
	$T theme mode light >> "$NOTES" 2>&1; sleep 2
}

# Light only: the welcome screen, the installer, Try R5 and Recovery have
# no dark look (owner, 10 Dec 2026), so a dark shot would be the same
# picture twice. The name keeps "-light", as the website expects.
light() { shot "$1-light"; }

want() {
	[ -z "$groups" ] && return 0
	case ",$groups," in *",$1,"*) return 0;; esac
	return 1
}

# shown SIGNATURE TITLE: true while that window is on screen.
shown() {
	[ "$(HEY -o "$1" get Hidden of Window "$2" 2> /dev/null)" = false ]
}

# wait_shown SIGNATURE TITLE SECONDS
wait_shown() {
	n=0
	while [ $n -lt "$3" ]; do
		shown "$1" "$2" && return 0
		sleep 1; n=$((n + 1))
	done
	return 1
}


# --- Before Sign in (root) ----------------------------------------------------

# The installer, on its own boot: Install R5 on the welcome screen, then
# every step onto the empty second disk (the run's own disk is the
# installation medium, which the installer does not show). The boot ends
# with the installer's own restart, ten seconds after Done.
root_installer() {
	if ! wait_shown "$WELCOME" "$PANEL" 300; then
		say "missing welcome screen"
		return 1
	fi
	sleep 15
	# Install R5, as the card and Next do (BootPromptWindow.cpp).
	HEY -s "$WELCOME" set Value of View install of Window "$PANEL" to 1 \
		> /dev/null 2>&1
	HEY -s "$WELCOME" $MSG_WELCOME_NEXT of Window "$PANEL" > /dev/null 2>&1
	if ! wait_shown "$INSTALLER" "$PANEL" 60; then
		note "installer: hey did not start it, clicking Install R5"
		say "click $WELCOME_INSTALL_CARD_X $WELCOME_INSTALL_CARD_Y"
		sleep 2
		say "key ret"
		if ! wait_shown "$INSTALLER" "$PANEL" 90; then
			say "missing installer"
			return 1
		fi
	fi
	sleep 10
	next() {
		HEY -s "$INSTALLER" $MSG_INSTALL_NEXT of Window "$PANEL" \
			> /dev/null 2>&1
		sleep 4
	}
	expect "$INSTALLER=$PANEL" "$INSTALLER=backdrop"
	# Before you install, then Choose how to install (Erase disk is chosen
	# in advance), then Choose a disk: the only usable disk, the empty
	# second one, is chosen in advance.
	next
	next
	sleep 10
	light installer-disk
	next
	# Create your account: the name field has the focus; Tab skips the
	# suggested username.
	HEY -s "$INSTALLER" set Active of Window "$PANEL" to true \
		> /dev/null 2>&1
	sleep 1
	say "type $INSTALL_NAME"; sleep 2
	say "key tab"; sleep 1
	say "key tab"; sleep 1
	say "type $INSTALL_PASSWORD"; sleep 2
	say "key tab"; sleep 1
	say "type $INSTALL_PASSWORD"; sleep 2
	light installer-account
	next
	# Choose your location and keyboard (#5223): the search field has the
	# focus. "amster" leaves Europe and Netherlands (one zone, so the
	# country row is the zone, TimeZoneList.cpp); choosing that last row
	# sets "Netherlands (Amsterdam)". "Set the time automatically" stays on
	# and the keyboard stays as it is.
	say "type amster"; sleep 3
	rows=$(HEY -o "$INSTALLER" count Item of View cityList of Window \
		"$PANEL" 2> /dev/null)
	if [ -n "$rows" ] && [ "$rows" -gt 0 ]; then
		HEY -s "$INSTALLER" do Item $((rows - 1)) of View cityList of Window \
			"$PANEL" > /dev/null 2>&1
	else
		note "installer: no zone rows for amster ($rows)"
	fi
	sleep 2
	light installer-location
	next
	# Check and install, with the Location and Keyboard lines; then tick
	# "I have a backup", then Install.
	light installer-check
	HEY -s "$INSTALLER" set Value of View backup of Window "$PANEL" to 1 \
		> /dev/null 2>&1
	HEY -s "$INSTALLER" $MSG_BACKUP_TICKED of Window "$PANEL" \
		> /dev/null 2>&1
	sleep 2
	next
	# The erase alert ("Erase <disk>?"): tick the consent, then Erase.
	alert=""
	count=$(HEY -o "$INSTALLER" count Window 2> /dev/null)
	i=0
	while [ -n "$count" ] && [ $i -lt "$count" ]; do
		case "$(HEY -o "$INSTALLER" get Title of Window $i 2> /dev/null)" in
			Erase*) alert=$i;;
		esac
		i=$((i + 1))
	done
	if [ -z "$alert" ]; then
		say "missing installer erase alert"
		return 1
	fi
	HEY -s "$INSTALLER" set Value of View consent of Window $alert to 1 \
		> /dev/null 2>&1
	HEY -s "$INSTALLER" $MSG_ERASE_CONSENT of Window $alert > /dev/null 2>&1
	sleep 1
	HEY -s "$INSTALLER" $MSG_ERASE of Window $alert > /dev/null 2>&1
	# The whole install can be shorter than half a minute (a small recovery
	# partition), and ten seconds after Done the computer restarts by itself
	# (InstallWindow::_InstallFinished()). So nothing waits a fixed time:
	# the progress shot is taken as soon as Stop shows (only while
	# installing, _UpdateFooter()), and Done is looked for five times a
	# second.
	n=0
	label=""
	while [ $n -lt 300 ]; do
		[ "$(HEY -o "$INSTALLER" get Hidden of View stop of Window \
			"$PANEL" 2> /dev/null)" = false ] && break
		label=$(HEY -o "$INSTALLER" get Label of View next of Window \
			"$PANEL" 2> /dev/null)
		case "$label" in "Restart now"|"Try again") break;; esac
		sleep 0.2; n=$((n + 1))
	done
	case "$label" in
		"Restart now"|"Try again")
			note "installer: no progress shot, done after $n polls";
			say "missing installer progress (the install was too quick)";;
		*)
			# No window check here: it takes seconds, and Done may come.
			sleep 1
			say "expect installer-progress-light $EXPECT (not checked: racing)"
			say "shot installer-progress-light"
			sleep 1;;
	esac
	n=0
	while [ $n -lt 18000 ]; do
		label=$(HEY -o "$INSTALLER" get Label of View next of Window \
			"$PANEL" 2> /dev/null)
		case "$label" in "Restart now"|"Try again") break;; esac
		sleep 0.2; n=$((n + 1))
	done
	if [ "$label" != "Restart now" ]; then
		note "installer: ended with \"$label\" after $n polls"
		shot installer-failed
		say "missing installer finished"
		return 1
	fi
	# The installer has no setting that holds the restart. Its team is
	# paused (SIGSTOP) while the host takes the Done shot, so the countdown
	# waits; then it goes on (SIGCONT) and the installer restarts, after its
	# own sync(), which ends this boot. hey is not used while it is paused:
	# a paused program does not answer.
	team=$(roster -t 2> /dev/null | sed -n -E \
		"s|^ *([0-9]+) .*\($INSTALLER\)\$|\1|p" | head -n 1)
	sleep 0.5
	[ -n "$team" ] && kill -STOP "$team" 2> /dev/null
	note "installer: done after $n polls, team $team paused"
	say installed
	say "expect installer-done-light $EXPECT (not checked: paused)"
	say "shot installer-done-light"
	sleep 4
	[ -n "$team" ] && kill -CONT "$team" 2> /dev/null
	return 0
}

# The welcome screen and Sign in, then Try R5 signs in and the session's
# list (the UserBootscript) begins.
root_session() {
	if ! wait_shown "$WELCOME" "$PANEL" 300; then
		say "missing welcome screen"
		say "key ret"
		return 1
	fi
	sleep 15
	if want welcome; then
		expect "$WELCOME=$PANEL" "$WELCOME=backdrop"
		light welcome
	fi
	# Try R5 is chosen in advance: Next (Enter) goes to Sign in.
	HEY -s "$WELCOME" $MSG_WELCOME_NEXT of Window "$PANEL" > /dev/null 2>&1
	if ! wait_shown "$LOGIN" "Sign in" 120; then
		say "key ret"
		wait_shown "$LOGIN" "Sign in" 120 || say "missing Sign in"
	fi
	sleep 10
	if want welcome; then
		expect "$LOGIN=Sign in"
		both signin
	fi
	# Try R5's account has no password; Sign in's button has the focus
	# (LoginView::_FocusField()), so Enter signs in.
	tries=0
	while [ $tries -lt 4 ] && shown "$LOGIN" "Sign in"; do
		say "key ret"
		sleep 30
		tries=$((tries + 1))
	done
	return 0
}

if [ "$1" = "--root" ]; then
	NOTES=/boot/system/var/shots-root-notes.txt
	mode=$2
	groups=$3
	exec >> "$NOTES" 2>&1
	say root
	note "root $mode, groups $groups, uid $(id -u)"
	case "$mode" in
		installer) root_installer;;
		*) root_session;;
	esac
	note "root $mode finished: $?"
	[ "$mode" = installer ] && say done
	exit 0
fi


# --- The session (the person, after Sign in) -------------------------------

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
front() { hey -s "$1" set Active of Window 0 to true > /dev/null 2>&1; sleep 1; }
quit() { hey -s "$1" quit > /dev/null 2>&1; sleep 2; }
page() {
	/boot/system/preferences/Settings --page "$1" > /dev/null 2>&1 &
	sleep 6
	place $ST 360 160 1390 770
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
screenmode 1920 1080 32 >> "$NOTES" 2>&1
sleep 5
note "mode: $(screenmode -s 2>&1 | head -n 1)"
note "themes: $($T theme list 2>&1 | tr '\n' ' ')"
note "decorators: $($T decorator list 2>&1 | tr '\n' ' ')"

# The demo files into this person's own folders (the home may move, so the
# paths come from finddir, not from a fixed /boot/home).
docs=$(finddir B_USER_DOCUMENTS_DIRECTORY 2> /dev/null || echo "$HOME/Documents")
mkdir -p "$docs" "$HOME/Pictures"
cp -r /boot/home/users/user/shots-demo/Documents/. "$docs/" 2> /dev/null
for picture in /boot/home/users/user/shots-demo/Pictures/* \
		/boot/system/data/artwork/*.jpg /boot/system/data/artwork/*.png \
		/boot/system/data/backgrounds/*; do
	[ -f "$picture" ] && cp "$picture" "$HOME/Pictures/" 2> /dev/null
done
(cd "$HOME/Pictures" && tar -cf "$docs/Holiday photos.tar" . 2> /dev/null)
# The archive's type, so Tracker opens it as a folder (ArchiveFolders.cpp)
# and does not hand it to Expander.
mimeset -f "$docs/Holiday photos.tar" > /dev/null 2>&1
note "documents: $(ls "$docs" | tr '\n' ' ')"
note "archive type: $(catattr -d BEOS:TYPE "$docs/Holiday photos.tar" 2>&1)"
note "pictures: $(ls "$HOME/Pictures" | wc -l)"

$T theme "R5 Modern" light >> "$NOTES" 2>&1
$T strength balanced >> "$NOTES" 2>&1
deskbar_default
sleep 4
# Whatever the first start opened (a notification, a welcome window).
tidy

# --- The desktop: hero, Deskbar styles, window styles, glass ---------------
if want desktop; then
	# The website's first picture: Settings on Home and the Documents folder
	# side by side, with the Deskbar (R5, floating, top right) free on the
	# screen itself, so no cut-out of it is needed.
	folder=$(basename "$docs")
	expect "$ST" "$TR=$folder"
	page home
	place $ST 100 150 1130 760
	/boot/system/Tracker "$docs" > /dev/null 2>&1 &
	sleep 6
	hey -s $TR set Frame of Window "$folder" \
		to "BRect(1080,260,1640,860)" > /dev/null 2>&1
	hey -s $TR set Active of Window "$folder" to true > /dev/null 2>&1
	both hero
	hey -s $TR quit Window "$folder" > /dev/null 2>&1
	sleep 2
	expect "$ST"
	place $ST 360 160 1390 770
	both settings
	quit $ST

	# No theme card may read "(changed)" (owner, 10 Dec 2026): a Deskbar
	# that differs from the chosen theme's own Deskbar marks the theme as
	# changed (Themes.cpp, the Deskbar part). So each shot on the Theme page
	# uses a built-in theme as it is, and a theme brings its own Deskbar.
	page theme
	# Standard is the Deskbar of the theme "R5": square, floating, top
	# right. Never a square Deskbar under R5 Modern. Round is R5 Modern's.
	$T theme "R5" light >> "$NOTES" 2>&1; deskbar_at 3; sleep 3
	both deskbar-standard
	$T theme "R5 Modern" light >> "$NOTES" 2>&1; deskbar_default; sleep 3
	both deskbar-round
	quit $ST
	# The pill and the bar are layouts that no built-in theme has: they are
	# taken beside the Desktop and Deskbar page, where the layout is chosen,
	# not beside the theme cards.
	page deskbar
	deskbar 0 1 1 1; deskbar_at 3; both deskbar-pill
	deskbar 0 2 1 1; deskbar_at 0; both deskbar-bar
	deskbar_default
	quit $ST
	page theme
	both theme
	$T theme "R5" light >> "$NOTES" 2>&1; sleep 3
	both windows-r5
	$T theme "R5 Modern" light >> "$NOTES" 2>&1; sleep 3
	both windows-modern
	# Classic brings its own Deskbar (Classic, not floating).
	$T theme "Classic (Haiku)" light >> "$NOTES" 2>&1; deskbar_at 3; sleep 3
	both windows-classic
	$T theme "R5 Modern" light >> "$NOTES" 2>&1
	deskbar_default
	quit $ST
	tidy

	# Glassy: Writan's menu bar, toolbar, side panel and status line are
	# glass (WritanWindow.cpp). Its left half lies over a photo in ShowImage,
	# so the frost has colour and shapes to blur.
	$T frosted on >> "$NOTES" 2>&1
	$T strength glassy >> "$NOTES" 2>&1
	photo=$(ls "$HOME/Pictures"/*.jpg 2> /dev/null | head -n 1)
	[ -z "$photo" ] && photo=$(ls "$HOME/Pictures"/* 2> /dev/null | head -n 1)
	expect "$SHOWIMAGE" "$WRITAN"
	if start /boot/system/apps/ShowImage "$photo"; then
		place $SHOWIMAGE 140 110 1060 760
	fi
	if start /boot/system/apps/Writan "$docs/Letter.odt"; then
		place $WRITAN 620 260 1640 980
		front $WRITAN
	fi
	both glassy
	$T strength balanced >> "$NOTES" 2>&1
	quit $WRITAN; quit $SHOWIMAGE
	tidy

	# Terminal's own colours follow the theme since #5207.
	expect "$TERMINAL"
	start /boot/system/apps/Terminal && place $TERMINAL 420 240 1320 780
	both terminal
	quit $TERMINAL
	tidy
fi

# --- Graphics: VulkanTeapot, vkQuake II, About R5 ----------------------------
if want graphics; then
	# The teapot in front of About R5, over its left edge, so the shadow
	# of the composed window falls on the page.
	page about
	place $ST 980 160 1800 800
	for teapot in /boot/system/demos/VulkanTeapot /boot/system/bin/VulkanTeapot; do
		if [ -x "$teapot" ]; then
			"$teapot" > /dev/null 2>&1 &
			sleep 12
			place $TEAPOT 560 300 1100 760
			front $TEAPOT
			break
		fi
	done
	expect "$ST" "$TEAPOT"
	both vulkan
	quit $TEAPOT
	quit $ST
	tidy

	# vkQuake II's first start, which offers the demo: taken while the game
	# has no data yet, then closed.
	if start /boot/system/apps/vkQuake2/vkQuake2; then
		expect "$Q2"
		both vkquake2-first-start
		quit $Q2
	fi
	tidy

	# vkQuake II in the game. The host downloaded the official Quake II demo
	# (the one the first start offers), checked its SHA-256, and planted its
	# pak0.pak in shots-demo/q2 with the map to open. It goes where the
	# first start puts it: r5_get_settings_dir() is B_USER_SETTINGS_DIRECTORY
	# plus "vkQuake2" (vkQuake2 fork, r5/r5_app.cpp, at the commit in
	# distro/vkquake2/vkquake2.ref), and r5_find_existing_game_data() looks
	# for pak0.pak in its baseq2. The game then starts at once with that
	# folder as basedir; an autoexec.cfg there opens the map, and the
	# console closes by itself when the level is loaded. Without the demo
	# there is no shot: a console is no picture of the game.
	q2=/boot/home/users/user/shots-demo/q2
	if [ -f "$q2/pak0.pak" ] && [ -f "$q2/map" ]; then
		level=$(cat "$q2/map")
		base="$(finddir B_USER_SETTINGS_DIRECTORY)/vkQuake2/baseq2"
		mkdir -p "$base"
		cp "$q2/pak0.pak" "$base/pak0.pak"
		printf 'map %s\n' "$level" > "$base/autoexec.cfg"
		note "vkquake2: demo in $base, map $level"
		if start /boot/system/apps/vkQuake2/vkQuake2 +map "$level"; then
			expect "$Q2"
			sleep 50
			front $Q2
			sleep 5
			both vkquake2
			quit $Q2
		fi
		rm -f "$base/autoexec.cfg"
	else
		note "vkquake2: no demo from the host; scene skipped"
		say "missing vkQuake2 demo (the host could not download it)"
	fi
	tidy
	expect "$ST"
	page about
	both about
	quit $ST
	tidy
fi

# --- Settings pages -------------------------------------------------------
if want settings; then
	expect "$ST"
	for id in information display power gamecontrollers notifications \
			network wifi bluetooth accounts wallpaper deskbar whatsnew; do
		page $id
		both "settings-$id"
		quit $ST
	done
	tidy
fi

# --- Programs -------------------------------------------------------------
if want programs; then
	expect "$WRITAN"
	if start /boot/system/apps/Writan "$docs/Letter.odt"; then
		place $WRITAN 300 90 1500 1000
		both writan
		quit $WRITAN
	fi
	if start /boot/system/apps/Writan "$docs/Newsletter.odt"; then
		place $WRITAN 300 90 1500 1000
		both writan-review
		quit $WRITAN
	fi
	tidy

	# Tracker: the documents in the grid, with PDF and picture previews.
	folder=$(basename "$docs")
	expect "$TR=$folder"
	/boot/system/Tracker "$docs" > /dev/null 2>&1 &
	sleep 6
	hey -s $TR set Frame of Window "$folder" \
		to "BRect(360,160,1400,800)" > /dev/null 2>&1
	both tracker
	hey -s $TR quit Window "$folder" > /dev/null 2>&1
	sleep 2

	# The archive opens as a read-only folder (the Archive Kit): Tracker
	# browses it in a window named after the file, "Holiday photos.tar"
	# (lead's run, 10 Dec 2026), with R5's wallpapers inside.
	archive="Holiday photos.tar"
	expect "$TR=$archive"
	/boot/system/Tracker "$docs/$archive" > /dev/null 2>&1 &
	sleep 8
	hey -s $TR set Frame of Window "$archive" \
		to "BRect(360,160,1400,800)" > /dev/null 2>&1
	sleep 3
	both tracker-archive
	hey -s $TR quit Window "$archive" > /dev/null 2>&1
	quit $EXPANDER
	tidy

	# Aomi with the R5 website (QEMU usernet reaches the internet).
	expect application/x-vnd.R5-Aomi
	if start /boot/system/apps/Aomi https://r5-operating-system.github.io/; then
		sleep 20
		place application/x-vnd.R5-Aomi 260 80 1660 1000
		both aomi
		quit application/x-vnd.R5-Aomi
	fi
	tidy
	expect application/x-vnd.R5-DeviceManager
	if start /boot/system/apps/DeviceManager; then
		place application/x-vnd.R5-DeviceManager 400 160 1400 820
		both devicemanager
		quit application/x-vnd.R5-DeviceManager
	fi
	tidy
	expect application/x-vnd.R5-MidiMonitor
	if start /boot/system/apps/MidiMonitor; then
		place application/x-vnd.R5-MidiMonitor 460 200 1400 760
		both midimonitor
		quit application/x-vnd.R5-MidiMonitor
	fi
	tidy
fi

$T theme "R5 Modern" light >> "$NOTES" 2>&1
deskbar_default
say done
