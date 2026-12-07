#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The root side of scripts/zipfolder-guest.sh, from a system launch job
# (TRTEST_ROOT of scripts/qemu-tracker-cleanup.py). It tries an opened zip
# as someone else: uid and gid 2001, which no person on the image has,
# through "trcopy as". The guest asks by writing /tmp/zt-req
# ("MOUNTPOINT DEVICE ROOTINODE FOLDERINODE"); the answer is /tmp/zt-res.
# It also says which uid the archivefs server runs as.
cp /boot/home/trcopy /tmp/zt-trcopy
chmod 755 /tmp/zt-trcopy
as() { /tmp/zt-trcopy as 2001 2001 "$@" 2>&1 | tr '\n' ' '; }
n=0
while [ $n -lt 2400 ]; do
	if [ -f /tmp/zt-req ]; then
		set -- $(cat /tmp/zt-req)
		rm -f /tmp/zt-req
		{
			echo "other ls: $(as /bin/ls "$1"; echo rc=$?)"
			echo "other cat: $(as /bin/cat "$1/readme.txt"; echo rc=$?)"
			echo "other readref root: $(as /tmp/zt-trcopy readref "$2" "$3" readme.txt)"
			echo "other readref folder: $(as /tmp/zt-trcopy readref "$2" "$4" a.txt)"
			echo "other mount point: $(ls -ld "$1" 2>&1)"
			echo "servers: $(ps | grep userlandfs_server | grep -v grep \
				| tr -s ' ' | tr '\n' ';')"
		} > /tmp/zt-res.tmp 2>&1
		chmod 644 /tmp/zt-res.tmp
		mv /tmp/zt-res.tmp /tmp/zt-res
	fi
	sleep 1
	n=$((n + 1))
done
