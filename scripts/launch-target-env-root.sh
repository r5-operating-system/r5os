#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #5538: the launch targets recovery, first_boot and
# installer give their programs the values of SetupEnvironment. Run as root
# by a launch job of scripts/qemu-stability-tests.py (STAB_ROOT). Two starts:
#
#   1. add one job to each target (a file in the system's launch settings)
#      and restart, because launch_daemon reads them at the start.
#   2. start each of these jobs. It gets the environment of its target; the
#      programs of the targets themselves are not started.
#
# Every line for the host starts with "stab:"; the last one is "stab: done".
# Before the fix every "5538" line is FAIL.
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
jobs=/boot/system/settings/launch/r5-env-check
check=/boot/system/var/r5-env-check.sh
targets="recovery first_boot installer"

if [ ! -f "$jobs" ]; then
	cat > "$check" <<'END'
#!/bin/sh
say() { echo "stab: 5538 $*" > /dev/dprintf 2> /dev/null; }
# env shows what was handed over, not the default of the shell
has() {
	line=$(/bin/env | /bin/grep "^$2=" | /bin/head -1)
	case "$line" in
		"$2="*"$3"*) say "PASS $1 $line" ;;
		*) say "FAIL $1 $2: \"$line\"" ;;
	esac
}
has "$1" PATH /boot/system/apps
has "$1" LIBRARY_PATH /boot/system/lib
has "$1" ADDON_PATH /boot/system/add-ons
has "$1" HOME /boot/system/var/root
has "$1" LC_MESSAGES ""
if /bin/env | /bin/grep -q /boot/home/users; then
	say "FAIL $1 has a folder of a person"
else
	say "PASS $1 no folder of a person"
fi
END
	chmod 755 "$check"
	for target in $targets; do
		printf 'target %s {\n\tjob r5-env-%s {\n' "$target" "$target"
		printf '\t\tlaunch /bin/sh %s %s\n\t\tlegacy\n\t}\n}\n' \
			"$check" "$target"
	done > "$jobs"
	say "5538 jobs added, restarting"
	sync
	/bin/shutdown -r
	exit 0
fi

sleep 20
for target in $targets; do
	/bin/launch_roster start "r5-env-$target" > /dev/null 2>&1 \
		|| say "5538 FAIL $target: the job did not start"
	sleep 5
done
rm -f "$jobs" "$check"
sync
say done
