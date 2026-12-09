#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Skia on Lavapipe after the #4917 follow-ups (6 Dec 2026): the compare set
# against Painter (r5-draw-compare, needs gpu_debug true), drawing into 0-
# and 1-pixel windows and bitmaps (zero_size_draw), then app_server's time
# and memory under app_quit_stress's blocker picture (2048 ops, as in the
# #4917 run), app_quit_stress (2048- and 256-op blocker) and window_stress.
# Planted as /boot/home/users/user/stabtest by scripts/qemu-stability-tests.py with
#   STAB_GUEST=scripts/skia-direct-guest.sh STAB_ROOT=scripts/skia-mem-root.sh
#   STAB_FILES="window_stress app_quit_stress zero_size_draw"
#   STAB_RADEON="gpu_draw true;gpu_compositor_lavapipe true;gpu_debug true"
mkdir /tmp/stabtest.lock 2>/dev/null || exit 0
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
# ps shows a team's arguments after its path: the id is the fourth field
# from the end (Id, Threads, Gid, Uid). Waits until the teams are gone.
stop_aqs() {
	kill -9 $(ps | awk '/app_quit_stress/ && !/awk/ {print $(NF-3)}') \
		2>/dev/null
	sleep 2
	say "left: $(ps | grep -c '[a]pp_quit_stress')"
}
# frame SIGNATURE LEFT TOP RIGHT BOTTOM: moves and sizes the first
# window of a running program through scripting (its own looper); tries
# for 10 s while the program starts, and reports hey's answer otherwise
frame() {
	i=0
	while [ $i -lt 5 ]; do
		answer=$(hey "$1" set Frame of Window 0 to \
			"BRect($2,$3,$4,$5)" 2>&1) && return 0
		sleep 2
		i=$((i + 1))
	done
	say "hey failed: $(echo $answer | head -c 120)"
}
T=/boot/home/users/user/stabtests
H=/boot/home/users/user
say start
sleep 5
screenmode 1280 800 32 >/dev/null 2>&1
say "radeon_hd: $(tr '\n' ' ' < /boot/system/settings/kernel/drivers/radeon_hd)"
say "budget: $(grep 'gpu draw budget' /var/log/syslog | tail -1)"
say "raster: $(grep -c 'gpu draw raster' /var/log/syslog) $(grep 'gpu draw raster' /var/log/syslog | tail -1)"

# 1. pixels: Skia against Painter, in app_server (classic look, the limits
# of docs/APP-SERVER-GPU-DRAWING.md part 5). Only with gpu_debug true;
# without it the timing matches the #4917 run (no per-compose CPU compare).
if grep -q "gpu_debug true" /boot/system/settings/kernel/drivers/radeon_hd; then
r5-draw-compare > $H/draw-compare.log 2>&1
say "compare exit $?: $(tail -1 $H/draw-compare.log)"
grep "FAIL\|refused" $H/draw-compare.log | head -40 | while IFS= read -r line; do
	say "compare $line"
done
for only in gradient mode- pattern-; do
	r5-draw-compare --dump --only $only >> $H/draw-compare-dump.log 2>&1
done
say "dumps: $(ls $H/draw-compare 2>/dev/null | wc -l)"
r5-draw-compare --time --only gradient > $H/draw-time.log 2>&1
grep "draw-time" $H/draw-time.log | while IFS= read -r line; do
	say "$line"
done
fi

# 2. 0- and 1-pixel windows, views and bitmaps; masks without pixels
"$T/zero_size_draw" 5 2>&1 | tail -3 | while IFS= read -r line; do
	say "zero $line"
done
say shot after-zero

# 2b. drag frame time: a StyledEdit window dragged by its tab for about
# 20 s while nothing else draws; with gpu_debug the compositor logs the
# median compose time and draw time of each 10 s
/boot/system/apps/StyledEdit &
sleep 5
frame application/x-vnd.Haiku-StyledEdit 100 100 600 500
sleep 11
i=0
while [ $i -lt 6 ]; do
	say drag 140 88 540 388; sleep 2
	say drag 540 388 140 88; sleep 2
	i=$((i + 1))
done
say shot drag-end
grep "compose median\|draw median" /var/log/syslog | tail -4 |
	while IFS= read -r line; do say "drag-frame $line"; done
kill -9 $(ps | awk '/StyledEdit/ && !/awk/ {print $(NF-3)}') 2>/dev/null
sleep 2

# 3. the #4917 blocker: one 2048-op picture after another
APP_QUIT_STRESS_MAX_OPS=2048 "$T/app_quit_stress" --blocker 600000 \
	2>&1 | while IFS= read -r line; do say "blocker $line"; done &
i=0
while [ $i -lt 6 ]; do
	sleep 10
	i=$((i + 1))
	[ $i -eq 3 ] && say shot blocker-30s
done
say shot blocker-end
stop_aqs
sleep 10

# 3b. the race of audit A1-1: while a picture waits for the GPU, the
# Desktop lock is free, so the Desktop may move, resize or hide the window.
# A 256-op blocker alone: drag its tab and its lower right corner
# (scripts/qemu-stability-tests.py moves the mouse on "stab: drag"),
# switch workspaces from another team, then let the blocker minimize and
# restore itself. Then app_quit_stress with the 256-op blocker and the
# same drags alongside. Shots show where the picture lands.
as_team() { ps | awk '/app_server/ && !/awk/ {print $2; exit}'; }
say "race app_server $(as_team)"
blocker_run() {
	APP_QUIT_STRESS_MAX_OPS=256 "$T/app_quit_stress" --blocker 4500 \
		2>&1 | while IFS= read -r line; do say "race $line"; done &
	sleep 15
}
drags() {
	for i in 1 2 3; do
		say drag 90 28 300 150; sleep 2
		say shot race-$1-moved-$i
		say drag 300 150 90 28; sleep 2
	done
	frame application/x-vnd.R5-app-quit-stress-blocker 40 40 1000 700
	sleep 2
	for i in 1 2; do
		say drag 1004 704 820 540; sleep 2
		say shot race-$1-resized-$i
		say drag 820 540 1004 704; sleep 2
	done
}
blocker_run
drags alone
"$T/app_quit_stress" --workspaces 20 2>&1 | while IFS= read -r line; do
	say "race $line"
done
sleep 6
say shot race-after-workspaces
stop_aqs
sleep 3
APP_QUIT_STRESS_MINIMIZE=1 blocker_run
sleep 20
stop_aqs
sleep 3
APP_QUIT_STRESS_MAX_OPS=256 "$T/app_quit_stress" 40 16 240 2>&1 |
	grep -v "teams done" | tail -4 |
	while IFS= read -r line; do say "race aqs256 $line"; done &
sleep 25
drags aqs
wait
sleep 3
say shot race-end
say "race app_server $(as_team) slow $(grep -c "doesn't respond after 3 s" /var/log/syslog)"
say "race crash: $(grep -c 'debug_server\|PANIC\|segment violation' /var/log/syslog)"
grep 'debug_server\|PANIC\|segment violation' /var/log/syslog | head -6 |
	while IFS= read -r line; do say "race crash-line $line"; done

# 4. the stress tests of #4910: app_quit_stress with the 2048-op blocker
# (4 at a time, as run 2 of 6 Dec) and with the 256-op blocker (16 at a
# time, as the 4 Dec #4917 run, scripts/app-quit-stress-guest.sh), 40
# teams each to keep the boot short, then window_stress for 120 s
slow() { grep -c "doesn't respond after 3 s" /var/log/syslog 2>/dev/null; }
APP_QUIT_STRESS_MAX_OPS=2048 "$T/app_quit_stress" 40 4 240 2>&1 |
	grep -v "teams done" | tail -4 |
	while IFS= read -r line; do say "aqs2048 $line"; done
say "slow windows so far: $(slow)"
APP_QUIT_STRESS_MAX_OPS=256 "$T/app_quit_stress" 40 16 240 2>&1 |
	grep -v "teams done" | tail -4 |
	while IFS= read -r line; do say "aqs256 $line"; done
say "slow windows so far: $(slow)"
"$T/window_stress" 120 4 2>&1 | tail -2 | while IFS= read -r line; do
	say "ws $line"
done

say "app_server after: $(ps | grep app_server | head -1)"
# the GPU failure ladder (audit 3.1, 3.7, A3-3): restarts and Skia CPU
grep "gpu draw restart\|gpu draw raster\|gpu draw off\|gpu compositor off" \
	/var/log/syslog | head -12 | while IFS= read -r line; do
	say "ladder $line"
done
say "reserve-failures $(grep -c 'Failed to reserve' /var/log/syslog)"
say "low-resource $(grep -c 'low resource' /var/log/syslog)"
say "wait-ended $(grep -c 'wait for the GPU ended' /var/log/syslog)"
grep "Out of memory\|abort\|debugger\|crash\|gpu draw" /var/log/syslog 2>/dev/null |
	tail -12 | while IFS= read -r line; do say "syslog $line"; done
ls /boot/system/cache/debug $H/Desktop 2>/dev/null | grep -i "report\|debug" |
	head -5 | while IFS= read -r line; do say "debug-report $line"; done
cp /var/log/syslog $H/syslog-copy 2>/dev/null
say shot end
sync
say done
