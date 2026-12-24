#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Mount every host shared folder for the signed-in person.
# The Desktop entry is "VBox Share". VirtualBox share names cannot contain a space.
# Exit quietly when this is not a VirtualBox guest.
#
# Accounts and privilege audit P5 (9 Dec 2026): this runs as uid 0 while the
# person's own programs already run. It never makes, changes or mounts a
# path inside the person's home: a link put there took mkdir, chmod, chown
# and mount to a system file. The shares are mounted in
# /boot/system/var/vbox-shares/<uid>, which belongs to root while this script
# works in it and to the person afterwards (a mounted folder cannot be moved
# or replaced). The link "VBox Share" on the Desktop is made by the person,
# through r5-desktop, not by root.

# Login starts this without PATH (issue #5538); only the system's programs.
PATH=/bin:/boot/system/bin
export PATH

home=$1
login=$2
log=/boot/system/var/log/r5-vbox-shares.log
base=/boot/system/var/vbox-shares

if [ -z "$home" ] || [ ! -d "$home" ] || [ -z "$login" ]; then
	exit 0
fi
if [ ! -e /dev/misc/vboxguest ]; then
	exit 0
fi

control=/system/non-packaged/bin/VBoxControl
if [ ! -x "$control" ]; then
	echo "no VBoxControl" >> "$log"
	exit 0
fi

uid=$(stat -c %u "$home" 2>/dev/null) || uid=
gid=$(stat -c %g "$home" 2>/dev/null) || gid=
note() {
	echo "$*" >> "$log"
	echo "r5-vbox-shares: $*" > /dev/dprintf 2>/dev/null || true
}
case "$uid" in
""|0|*[!0-9]*)
	note "no person for $home"
	exit 0
	;;
esac
case "$gid" in
""|*[!0-9]*)
	exit 0
	;;
esac

# /boot/system/var belongs to root, so nobody else can put a link here.
if [ -L "$base" ]; then
	note "refused link $base"
	exit 0
fi
mkdir -p "$base" || exit 0
chown 0:0 "$base" || exit 0
chmod 755 "$base" || exit 0
shares="$base/$uid"
if [ -L "$shares" ] || { [ -e "$shares" ] && [ ! -d "$shares" ]; }; then
	rm -f "$shares" || exit 0
fi
mkdir -p "$shares" || exit 0
# Back to root before anything inside is touched: from here on the person
# cannot add, move or replace an entry while this script works.
chown 0:0 "$shares" || exit 0
chmod 700 "$shares" || exit 0

note "start $home"
list=""
try=0
while [ "$try" -lt 8 ]; do
	list=$("$control" sharedfolder list 2>>"$log") || true
	case "$list" in
	*" - "*)
		break
		;;
	esac
	try=$((try + 1))
	sleep 1
done
note "list try $try"
n=0
printf '%s\n' "$list" | while IFS= read -r line; do
	case "$line" in
	[0-9][0-9]" - "*)
		name=${line#*- }
		name=${name%% [*}
		;;
	*)
		continue
		;;
	esac
	# Trim spaces. Reject a path, a hidden name, or an empty name.
	name=$(printf '%s' "$name" | sed 's/^[[:space:]]*//;s/[[:space:]]*$//')
	case "$name" in
	""|.*|*/*|*..*|-*|" ")
		note "skip $line"
		continue
		;;
	esac
	n=$((n + 1))
	if [ "$n" -eq 1 ]; then
		label="VBox Share"
	else
		label="VBox Share $n"
	fi
	dest="$shares/$label"
	if [ -L "$dest" ] || { [ -e "$dest" ] && [ ! -d "$dest" ]; }; then
		rm -f "$dest" || continue
	fi
	mkdir -p "$dest" || continue
	chmod 700 "$dest" || true
	chown "$uid:$gid" "$dest" || true
	if mount -t vboxsf -p "$name" "$dest" >>"$log" 2>&1; then
		note "mounted $name $dest"
	else
		note "mount failed $name"
	fi
	# The Desktop link, made by the person. An empty folder of the same
	# name (where older builds mounted the share) is removed first.
	/system/apps/r5-desktop --user "$login" /bin/sh -c '
		link="$HOME/Desktop/$2"
		mkdir -p "$HOME/Desktop" || exit 0
		if [ -d "$link" ] && [ ! -L "$link" ]; then
			rmdir "$link" 2>/dev/null || exit 0
		fi
		[ -L "$link" ] || ln -s "$1" "$link"
	' sh "$dest" "$label" >>"$log" 2>&1 || note "no link for $label"
done
# The person's own folder again; the parent belongs to root, so this cannot
# follow a link.
chown "$uid:$gid" "$shares" || true
chmod 700 "$shares" || true
exit 0
