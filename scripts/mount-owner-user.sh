#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Who owns a USB stick (#4946), the side of a person who signed in.
# scripts/qemu-mount-owner.py plants this as /boot/home/mouser; each person's
# UserBootscript starts it in their own session. It says who signed in, then
# does what the root side asks in /tmp/mo-req-<login>:
#   ops <path>  create, rename, mkdir, rmdir and delete on a stick
#   switch      Deskbar's "Switch user…" (Deskbar asks Login)
#   logout      Deskbar's "Log out" (Deskbar shows its alert, then asks Login)
me=$(id -un)
mkdir "/tmp/mouser-$me.lock" 2> /dev/null || exit 0
say() { echo "mo: $*" > /dev/dprintf 2> /dev/null; }
say "session $me: $(id)"
id -u > "/tmp/mo-uid-$me.tmp" && mv "/tmp/mo-uid-$me.tmp" "/tmp/mo-uid-$me"
req="/tmp/mo-req-$me"
res="/tmp/mo-res-$me"
n=0
while [ $n -lt 3000 ]; do
	if [ -s "$req" ] && [ ! -e "$res" ]; then
		what=$(cat "$req")
		case "$what" in
			ops\ *)
				sh /tmp/moops "${what#ops }" > "$res.tmp" 2>&1 ;;
			switch)
				hey -s application/x-vnd.Be-TSKB 'swtu' > "$res.tmp" 2>&1; echo "sent $?" >> "$res.tmp" ;;
			logout)
				hey -s application/x-vnd.Be-TSKB 'lout' > "$res.tmp" 2>&1; echo "sent $?" >> "$res.tmp" ;;
			*)
				echo "unknown request" > "$res.tmp" ;;
		esac
		mv "$res.tmp" "$res"
	fi
	sleep 1
	n=$((n + 1))
done
