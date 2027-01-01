#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The QEMU check of #5538: the launch targets recovery, first_boot and
# installer give their programs the values of SetupEnvironment. Run as root
# by a launch job of scripts/qemu-stability-tests.py (STAB_ROOT). Two starts:
#
#   1. in a launch file, turn the programs of these targets off and add one
#      job to each, then restart, because launch_daemon reads it at the start.
#   2. start the targets. The added job gets the environment of its target.
#
# The targets belong to the launch_daemon of the session of uid 0, which
# reads settings/user_launch. In settings/launch the daemon of the system
# makes targets of its own with these names, without "env". And a job only
# runs when its target was started: "launch_roster start <job>" says it
# worked, but launch_daemon skips the job (Job::CheckCondition()).
#
# Every line for the host starts with "stab:"; the last one is "stab: done".
# Before the fix the lines on PATH and the folders are FAIL.
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
folder=/boot/system/settings/user_launch
jobs=$folder/r5-env-check
check=/boot/system/var/r5-env-check.sh
ended=/boot/system/var/r5-env-ended
targets="recovery first_boot installer"

fail() {
	say "5538 FAIL $*"
	rm -f "$jobs" "$check" "$ended".*
	sync
	say done
	exit 1
}

# What launch_daemon knows of a target and its job, when no line came.
details() {
	for name in "$1" "r5-env-$1"; do
		/bin/launch_roster info "$name" 2>&1 \
			| while read -r line; do say "5538 INFO info $line"; done
	done
	/bin/launch_roster log --limit 12 "r5-env-$1" 2>&1 \
		| while read -r line; do say "5538 INFO log $line"; done
}

if [ ! -f "$jobs" ]; then
	mkdir -p "$folder" /boot/system/var
	rm -f "$ended".*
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
: > "/boot/system/var/r5-env-ended.$1"
END
	for target in $targets; do
		printf 'target %s {\n' "$target"
		case $target in
			recovery) own="x-vnd.R5OS-recovery-deskbar x-vnd.R5-Recovery" ;;
			first_boot) own=x-vnd.Haiku-FirstBootPrompt ;;
			installer) own=x-vnd.Haiku-Installer ;;
		esac
		for name in $own; do
			printf '\tjob %s {\n\t\tdisabled\n\t}\n' "$name"
		done
		printf '\tjob r5-env-%s {\n' "$target"
		printf '\t\tlaunch /bin/sh %s %s\n\t\tlegacy\n\t}\n}\n' \
			"$check" "$target"
	done > "$jobs"
	[ -s "$check" ] || fail "cannot write $check"
	[ "$(grep -c 'job r5-env-' "$jobs")" = 3 ] || fail "cannot write $jobs"
	say "5538 jobs added, restarting in 60 seconds"
	sync
	# Not at once: a restart before app_server is up can hang the registrar
	# (found while this script was tested, 23 Dec 2026).
	sleep 60
	/bin/shutdown -r
	exit 0
fi

sleep 20
for target in $targets; do
	rm -f "$ended.$target"
	/bin/launch_roster start "$target" > /dev/null 2>&1 \
		|| say "5538 FAIL $target: the target did not start"
	n=0
	while [ ! -e "$ended.$target" ] && [ $n -lt 20 ]; do
		sleep 1
		n=$((n + 1))
	done
	if [ ! -e "$ended.$target" ]; then
		say "5538 FAIL $target: the job did not run"
		details "$target"
	fi
done
rm -f "$jobs" "$check" "$ended".*
sync
say done
