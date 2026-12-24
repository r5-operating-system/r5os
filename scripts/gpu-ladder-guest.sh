#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# #5907: the reset ladder of app_server, forced in QEMU (Lavapipe). One run
# for each set of settings, through scripts/qemu-stability-tests.py:
#
#   STAB_GUEST=scripts/gpu-ladder-guest.sh STAB_RADEON="<settings>"
#
#   A  gpu_draw_raster false;gpu_draw_fail true
#   B  gpu_draw_raster false;gpu_compositor_fail true
#   C  gpu_draw_raster false;gpu_draw_fail true;gpu_compositor_fail true
#   D  gpu_draw_raster false;gpu_draw_fail true;gpu_draw_fail_restart true
#   E  gpu_draw_raster false;gpu_compositor_timeout true
#
# gpu_draw_raster false lets Skia draw through Lavapipe as through a GPU.
# Without a GPU the ladder's first restart is Skia CPU (device 1). A ends
# there. gpu_compositor_fail counts for each desktop, so in B and C Sign in
# and the person's desktop may fail on one device or on two. E always fails
# on both. After a second device the windows go to Painter, the step at
# which the desktop stopped in the debugger. Two desktops on one device
# each report its failure; that is one failed device, and one restart.
# QEMU has no GPU to reset: the restart on the same GPU is not tested here.
mkdir /tmp/stabtest.lock 2>/dev/null || exit 0
PATH=/boot/system/bin:/bin:/boot/system/apps:/boot/system/preferences:$PATH
export PATH
SYSLOG=/var/log/syslog
SETTINGS=/boot/system/settings/kernel/drivers/radeon_hd
STYLED=application/x-vnd.Haiku-StyledEdit
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }
bad=0
check() {
	if [ "$2" = 1 ]; then
		say "PASS $1"
	else
		say "FAIL $1"
		bad=1
	fi
}
is() { [ "$@" ] && echo 1 || echo 0; }
set_to() { grep -q "^[[:space:]]*$1[[:space:]]*true" "$SETTINGS" && echo 1 || echo 0; }

# This start's syslog, over a rotation
this_boot() {
	{ cat "$SYSLOG.1" "$SYSLOG.old" 2> /dev/null; cat "$SYSLOG"; } | awk '
		/Welcome to the Haiku boot loader/ { n = 0 }
		{ line[++n] = $0 }
		END { for (i = 1; i <= n; i++) print line[i] }'
}

say start
say "settings: $(tr '\n' ' ' < "$SETTINGS")"

# windows that draw, move, change size, close and open: for 60 s, or
# 100 s with the fence that never comes (twice 20 s before it counts)
timeout=$(set_to gpu_compositor_timeout)
end=$(($(date +%s) + 60 + timeout * 40))
while [ "$(date +%s)" -lt "$end" ]; do
	StyledEdit > /dev/null 2>&1 &
	i=0
	while [ $i -lt 10 ]; do
		hey $STYLED get Frame of Window 0 > /dev/null 2>&1 && break
		sleep 1
		i=$((i + 1))
	done
	for frame in 60,60,700,500 80,80,980,640 120,120,400,300; do
		hey $STYLED set Frame of Window 0 to "BRect($frame)" \
			> /dev/null 2>&1
		sleep 1
	done
	hey $STYLED quit > /dev/null 2>&1
	sleep 1
done
StyledEdit > /dev/null 2>&1 &
sleep 4
say "shot end"
sleep 3

log=/tmp/gpu-ladder.log
this_boot > "$log"
grep "gpu draw\|gpu compositor\|earlier device\|compositor device\|vkCreateDevice\|compose late.*skipped 0" \
	"$log" | tail -40 | while IFS= read -r line; do
	say "log ${line#*app_server: }"
done

failed=$(grep -c 'gpu draw failed:' "$log")
devices=$(sed -n 's/.*gpu draw failed:.*device \([0-9]*\)).*/\1/p' "$log" \
	| sort -u | wc -l)
restarts=$(grep -c 'gpu draw restart [0-9]*:' "$log")
off=$(grep -c 'gpu draw off:\|gpu compositor off:' "$log")
say "failures $failed on $devices devices, restarts $restarts, off $off"

check "a failure was forced" "$(is "$failed" -ge 1)"
check "one restart" "$(is "$restarts" -eq 1)"
check "a stopped run is not a failure (no 'failed: draw')" \
	"$(is "$(grep -c 'gpu draw failed: draw' "$log")" -eq 0)"
if [ "$timeout" = 1 ]; then
	check "both devices failed" "$(is "$devices" -eq 2)"
fi
if [ "$devices" -ge 2 ]; then
	check "after the second failed device the windows are Painter's" \
		"$(is "$off" -ge 1)"
else
	check "one failed device: the ladder ends on Skia CPU" \
		"$(is "$off" -eq 0)"
	check "the drawing moved" \
		"$(is "$(grep -c 'gpu draw restarted on skia cpu' "$log")" -ge 1)"
fi
check "app_server runs" "$(is "$(ps | grep -c '[/]app_server')" -ge 1)"
check "nothing in the debugger" \
	"$(is "$(grep -c 'entered the debugger\|app_server.*Segment violation' "$log")" -eq 0)"
[ $bad = 0 ] && say "gpu ladder PASS" || say "gpu ladder FAIL"
sync
say done
