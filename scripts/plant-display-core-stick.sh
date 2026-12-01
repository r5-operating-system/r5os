#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
#
# Display Core stick (docs/DISPLAY-CORE.md): the usual stick settings
# (plant-m10-stick.sh: radeon_hd, syslog time stamps, a 4 MB syslog) plus
# the one-shot file radeon_hd_display_core_once, so the first start of the
# stick runs Display Core and every later start is the firmware scanout
# again, plus the marker and a 256 KiB report file, all written in place. Run in WSL after the anyboot jam, before write-stick.py.
set -eu
HAIKU=/home/nickr/r5os/haiku
IMG="$HAIKU/generated.x86_64/r5-os-anyboot.iso"
BFS="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/bfs_shell/bfs_shell"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
STAGE=/tmp/display-core-plant

bash "$ROOT/scripts/plant-m10-stick.sh"

rm -rf "$STAGE"
mkdir -p "$STAGE"
D=myfs/home/config/settings/kernel/drivers

# Options:
#   --multi-screen  "multi_screen true" is added to the radeon_hd settings
#                   that plant-m10-stick.sh just planted (docs/DISPLAY-CORE.md,
#                   "Extended desktop"); on by default since 1 Dec 2026.
#   --default       the one-shot file says "off", so the start shows what the
#                   defaults do (Display Core is on by default on a
#                   release-supported GPU since 1 Dec 2026).
#   --gpu-debug     "gpu_debug true" is added to the radeon_hd settings next to
#                   the Display Core defaults (#4768 fence-stall diagnostics).
MULTI=0
ONCE=on
GPU_DEBUG=0
for option in "$@"; do
	case "$option" in
		--multi-screen) MULTI=1 ;;
		--default) ONCE=off ;;
		--gpu-debug) GPU_DEBUG=1 ;;
		*) echo "plant FAIL: unknown option $option" >&2; exit 1 ;;
	esac
done
if [ $MULTI = 1 ] || [ $GPU_DEBUG = 1 ]; then
	"$BFS" --start-offset 6291456 "$IMG" > /dev/null 2>&1 <<EOT
cp $D/radeon_hd :$STAGE/radeon_hd
quit
EOT
	[ -s "$STAGE/radeon_hd" ] || { echo "plant FAIL: no radeon_hd" >&2; exit 1; }
	if [ $MULTI = 1 ]; then
		printf 'multi_screen true\n' >> "$STAGE/radeon_hd"
	fi
	if [ $GPU_DEBUG = 1 ]; then
		printf 'gpu_debug true\n' >> "$STAGE/radeon_hd"
	fi
	"$BFS" --start-offset 6291456 "$IMG" > /dev/null 2>&1 <<EOT
rm $D/radeon_hd
cp :$STAGE/radeon_hd $D/radeon_hd
quit
EOT
	if [ $MULTI = 1 ]; then
		if ! "$BFS" --start-offset 6291456 "$IMG" 2>/dev/null <<EOT \
			| grep -q "multi_screen true"
cat $D/radeon_hd
quit
EOT
		then
			echo "plant FAIL: multi_screen is not in the radeon_hd settings" >&2
			exit 1
		fi
		echo "planted multi_screen true"
	fi
	if [ $GPU_DEBUG = 1 ]; then
		if ! "$BFS" --start-offset 6291456 "$IMG" 2>/dev/null <<EOT \
			| grep -q "gpu_debug true"
cat $D/radeon_hd
quit
EOT
		then
			echo "plant FAIL: gpu_debug is not in the radeon_hd settings" >&2
			exit 1
		fi
		echo "planted gpu_debug true"
	fi
fi

# The three files exist before the start and are only written in place
# (r5_display_core.cpp, report()): BFS loses a file created or removed just
# before a forced power-off, but keeps synced writes into existing blocks.
if [ $ONCE = on ]; then
	printf 'on%61s\n' '' > "$STAGE/radeon_hd_display_core_once"
else
	printf 'off%60s\n' '' > "$STAGE/radeon_hd_display_core_once"
fi
printf '0%62s\n' '' > "$STAGE/radeon_hd_display_core_marker"
python3 -c "import sys; sys.stdout.write(' ' * 262143 + chr(10))" \
	> "$STAGE/radeon_hd_display_core_report"
"$BFS" --start-offset 6291456 "$IMG" <<EOT
rm $D/radeon_hd_display_core_once
rm $D/radeon_hd_display_core_marker
rm $D/radeon_hd_display_core_report
cp :$STAGE/radeon_hd_display_core_once $D/radeon_hd_display_core_once
cp :$STAGE/radeon_hd_display_core_marker $D/radeon_hd_display_core_marker
cp :$STAGE/radeon_hd_display_core_report $D/radeon_hd_display_core_report
quit
EOT
got=$("$BFS" --start-offset 6291456 "$IMG" <<EOT 2>/dev/null
cat $D/radeon_hd_display_core_once
cat $D/radeon_hd_display_core_marker
quit
EOT
)
if ! printf '%s\n' "$got" | grep -q "$ONCE \{20\}" \
	|| ! printf '%s\n' "$got" | grep -q "0 \{20\}"; then
	echo "plant FAIL: the display core files are not in the image" >&2
	exit 1
fi
echo "planted (display core once, marker, report)"
