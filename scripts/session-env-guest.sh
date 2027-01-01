#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# QEMU check for GitHub #5530: programs started from Tracker or Deskbar get
# the desktop environment (PATH, LIBRARY_PATH, ADDON_PATH, the locale) that
# r5-desktop reads from /system/boot/SetupEnvironment. The guest side, run
# as the signed-in person from the UserBootscript:
#
#   scripts/build-stability-tests.sh BIN
#   TRTEST_GUEST=scripts/session-env-guest.sh \
#   TRTEST_EXTRA=BIN/session_env_check \
#     scripts/qemu-tracker-cleanup.py IMAGE OUT
#
# Three checks, each one line "trtest: 5530 PASS|FAIL|INFO <what>" on the
# serial port and in OUT/notes.txt:
#   5530-boot     this script itself, started by Login through r5-desktop:
#                 PATH must be exported before the script touches it
#   5530-tracker  session_env_check opened by Tracker (distro/tests/login/
#                 session_env_check.cpp)
#   5530-deskbar  the same, opened by Deskbar
#   5530-login    the syslog: Login read the environment at this sign-in
#                 ("switch-timing: first sign-in uid=N environment=... ms
#                 read"), and no r5-desktop fell back to reading the script
#                 itself or found Login's list unreadable. Without this the
#                 three checks above could pass on a list that did not come
#                 from Login's one run per sign-in.
# All four must pass.
# The full values, the team that was asked and the started copy's parent
# team go to OUT/notes.txt, so a FAIL explains itself. Login's timing is in
# the syslog: "switch-timing: first sign-in uid=N environment=..." and
# "... tracker+deskbar=...".
#
# The harness signs in as the image's administrator "user"; a standard
# account is not covered here.

# Read before this script sets anything: what r5-desktop gave it.
boot_path=$(/bin/env | /bin/sed -n 's/^PATH=//p')
boot_library=$(/bin/env | /bin/sed -n 's/^LIBRARY_PATH=//p')

PATH=/boot/system/bin:/bin:$PATH
export PATH
out=/boot/home/users/user/trtest-out
mkdir -p "$out"
say() { echo "trtest: $*" > /dev/dprintf 2> /dev/null; }
note() { echo "$*" >> "$out/notes.txt"; }
result() { say "$*"; note "$*"; }
hh() { timeout 5 /bin/hey "$@"; }
C=/boot/home/users/user/session_env_check
chmod +x $C 2> /dev/null

say start
note "start $(date)"
note "5530-boot: PATH=$boot_path"
note "5530-boot: LIBRARY_PATH=$boot_library"
# /boot/system/apps is only in SetupEnvironment's PATH, not in the PATH=/bin
# that r5-desktop keeps when the script fails.
case ":$boot_path:" in
*:/boot/system/apps:*)
	case ":$boot_library:" in
	*:$HOME/config/non-packaged/lib:*)
		result "5530-boot PASS PATH and LIBRARY_PATH from SetupEnvironment"
		;;
	*)
		result "5530-boot FAIL LIBRARY_PATH (\"$boot_library\")"
		;;
	esac
	;;
*)
	result "5530-boot FAIL PATH not from SetupEnvironment (\"$boot_path\")"
	;;
esac

# Tracker and Deskbar must be up
n=0
while [ $n -lt 40 ] && ! hh application/x-vnd.Be-TSKB get Frame of Window 0 \
		> /dev/null 2>&1; do
	sleep 2; n=$((n + 1))
done
sleep 10

for which in tracker deskbar; do
	timeout 60 $C $which > "$out/5530-$which.txt" 2>&1
	sed "s/^/5530-$which: /" "$out/5530-$which.txt" >> "$out/notes.txt"
	last=$(tail -1 "$out/5530-$which.txt")
	case "$last" in
	"PASS "*)
		result "5530-$which PASS $(sed -n 's/^PATH=//p' "$out/5530-$which.txt")"
		;;
	*)
		result "5530-$which FAIL ${last:-no output}"
		;;
	esac
done

# After the Tracker and Deskbar launches, so their r5-desktop lines are in.
uid=$(id -u)
log=/var/log/syslog
read_line=$(grep "switch-timing: first sign-in uid=$uid environment=[0-9]* ms read" \
	$log 2> /dev/null | tail -1)
fallback=$(grep -c "r5-desktop: environment /system/boot/SetupEnvironment: [0-9]* variables" \
	$log 2> /dev/null)
unreadable=$(grep -c "r5-desktop: the environment from Login is unreadable" \
	$log 2> /dev/null)
other=$(grep "r5-desktop: environment " $log 2> /dev/null | tail -3)
note "5530-login: $read_line"
note "5530-login: fallback lines $fallback, unreadable lines $unreadable"
[ -n "$other" ] && note "5530-login: last r5-desktop lines: $other"
if [ ! -r $log ]; then
	result "5530-login FAIL $log is not readable for uid $uid"
elif [ -z "$read_line" ]; then
	result "5530-login FAIL no \"environment=... ms read\" line for uid $uid"
elif [ "${fallback:-0}" != 0 ] || [ "${unreadable:-0}" != 0 ]; then
	result "5530-login FAIL $fallback fallback and $unreadable unreadable lines"
else
	result "5530-login PASS Login read the environment once ($read_line)"
fi

say done
