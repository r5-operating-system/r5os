#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Skia on Lavapipe after the #4917 follow-ups (6 Dec 2026): the compare set
# against Painter (r5-draw-compare, needs gpu_debug true), drawing into 0-
# and 1-pixel windows and bitmaps (zero_size_draw), then app_server's time
# and memory under app_quit_stress's blocker picture (2048 ops, as in the
# #4917 run), app_quit_stress (2048- and 256-op blocker) and window_stress.
# Planted as /boot/home/stabtest by scripts/qemu-stability-tests.py with
#   STAB_GUEST=scripts/skia-direct-guest.sh STAB_ROOT=scripts/skia-mem-root.sh
#   STAB_FILES="window_stress app_quit_stress zero_size_draw"
#   STAB_RADEON="gpu_draw true;gpu_compositor_lavapipe true;gpu_debug true"
mkdir /tmp/stabtest.lock 2>/dev/null || exit 0
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
T=/boot/home/stabtests
H=/boot/home
say start
sleep 5
screenmode 1280 800 32 >/dev/null 2>&1
say "radeon_hd: $(tr '\n' ' ' < $H/config/settings/kernel/drivers/radeon_hd)"
say "budget: $(grep 'gpu draw budget' /var/log/syslog | tail -1)"
say "raster: $(grep -c 'gpu draw raster' /var/log/syslog) $(grep 'gpu draw raster' /var/log/syslog | tail -1)"

# 1. pixels: Skia against Painter, in app_server (classic look, the limits
# of docs/APP-SERVER-GPU-DRAWING.md part 5). Only with gpu_debug true;
# without it the timing matches the #4917 run (no per-compose CPU compare).
if grep -q "gpu_debug true" $H/config/settings/kernel/drivers/radeon_hd; then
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
kill $(ps | awk '/app_quit_stress/ {print $2}') 2>/dev/null
sleep 10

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
