#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for #5352 (PR #5429): the GPU self-test's WSI and window
# stages write their five files into the home of the person it runs as,
# not into /boot/home. Run as the signed-in "user" from the UserBootscript:
#
#   TRTEST_GUEST=scripts/selftest-home-5352-guest.sh \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# Login starts the self-test only with gpu_selftest in the driver settings,
# so this script runs /system/bin/r5-gpu-selftest itself. Without a render
# node (QEMU) it runs the Lavapipe stages and the window stages, including
# "window GLTeapot zink-cpu". Every result is one line
# "trtest: 5429 PASS|FAIL|INFO <what>" on the serial port and in
# OUT/notes.txt.

# Under the harness PATH is a shell variable but not exported.
PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
out=/boot/home/users/user/trtest-out
h=/boot/home/users/user
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
result() { say "$*"; note "$*"; }
pass() { result "5429 PASS $1"; }
fail() { result "5429 FAIL $1"; }
info() { result "5429 INFO $1"; }

say start
note "start $(date) uid $(id -u)"
home=$(/bin/finddir B_USER_DIRECTORY 2> /dev/null)
cache=$(/bin/finddir B_USER_CACHE_DIRECTORY 2> /dev/null)
info "uid $(id -u), home $home, cache $cache"
[ "$home" = "$h" ] || info "the home is not $h"

files="wsi.txt win-teapot.txt win-vkcube.txt win-glteapot.txt \
win-glteapot-zink-cpu.txt"
for f in $files; do
	rm -f "$home/$f"
	[ -e "/boot/home/$f" ] && note "before: /boot/home/$f exists"
done

# The self-test waits for Tracker and Deskbar, then 5 s; each stage has its
# own limit of 120 to 180 s.
started=$(date +%s)
/bin/timeout 1500 /system/bin/r5-gpu-selftest
code=$?
info "r5-gpu-selftest ended with $code after $(($(date +%s) - started)) s"
result_file="$cache/r5-gpu-selftest.txt"
if [ ! -f "$result_file" ]; then
	fail "no $result_file"
else
	cp "$result_file" "$out/r5-gpu-selftest.txt"
	grep -E '^stage (wsi|window)' "$result_file" | while read -r line; do
		note "$line"
	done
	if grep -q 'Permission denied' "$result_file"; then
		fail "the self-test result has Permission denied: $(grep -m 1 'Permission denied' "$result_file")"
	else
		pass "no Permission denied in the self-test result"
	fi
	# the exit line after each window stage (Lavapipe in QEMU may fail
	# for its own reasons; that is not this fix)
	awk '/^stage (wsi|window)/ { s = $0; sub(/ t [0-9]+$/, "", s);
		sub(/^stage /, "", s); w = 1; next }
		w && /^(exit|killed)/ { print s ": " $0; w = 0 }' \
		"$result_file" | while read -r line; do
		info "$line"
	done
fi

missing=""
for f in $files; do
	if [ -s "$home/$f" ]; then
		note "$f: $(wc -c < "$home/$f") bytes, $(ls -l "$home/$f" | awk '{print $3}')"
	else
		missing="$missing $f"
	fi
done
if [ -z "$missing" ]; then
	pass "all five files are in $home"
else
	fail "missing or empty in $home:$missing"
fi
stray=""
for f in $files; do
	[ -e "/boot/home/$f" ] && stray="$stray $f"
done
if [ -z "$stray" ]; then
	pass "none of the five files is in /boot/home"
else
	fail "in /boot/home:$stray"
fi
for f in $files; do
	[ -f "$home/$f" ] && cp "$home/$f" "$out/$f"
done

note "end $(date)"
/bin/timeout 60 /bin/sync; sleep 5
say done
