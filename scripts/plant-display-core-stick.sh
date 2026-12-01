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

# Options, each adding one line to the radeon_hd settings that
# plant-m10-stick.sh just planted (docs/DISPLAY-CORE.md):
#   --multi-screen  "multi_screen true", the extended desktop;
#   --seamless      "display_core_seamless true", keep the firmware's
#                   picture on the panel (no black flash).
LINES=""
for option in "$@"; do
	case "$option" in
		--multi-screen) LINES="$LINES multi_screen" ;;
		--seamless) LINES="$LINES display_core_seamless" ;;
		*) echo "plant FAIL: unknown option $option" >&2; exit 1 ;;
	esac
done
if [ -n "$LINES" ]; then
	"$BFS" --start-offset 6291456 "$IMG" > /dev/null 2>&1 <<EOT
cp $D/radeon_hd :$STAGE/radeon_hd
quit
EOT
	[ -s "$STAGE/radeon_hd" ] || { echo "plant FAIL: no radeon_hd" >&2; exit 1; }
	for name in $LINES; do
		printf '%s true\n' "$name" >> "$STAGE/radeon_hd"
	done
	"$BFS" --start-offset 6291456 "$IMG" > /dev/null 2>&1 <<EOT
rm $D/radeon_hd
cp :$STAGE/radeon_hd $D/radeon_hd
quit
EOT
	got=$("$BFS" --start-offset 6291456 "$IMG" 2>/dev/null <<EOT
cat $D/radeon_hd
quit
EOT
)
	for name in $LINES; do
		if ! printf '%s\n' "$got" | grep -q "$name true"; then
			echo "plant FAIL: $name is not in the radeon_hd settings" >&2
			exit 1
		fi
		echo "planted $name true"
	done
fi

# The three files exist before the start and are only written in place
# (r5_display_core.cpp, report()): BFS loses a file created or removed just
# before a forced power-off, but keeps synced writes into existing blocks.
printf 'on%61s\n' '' > "$STAGE/radeon_hd_display_core_once"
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
if ! printf '%s\n' "$got" | grep -q "on \{20\}" \
	|| ! printf '%s\n' "$got" | grep -q "0 \{20\}"; then
	echo "plant FAIL: the display core files are not in the image" >&2
	exit 1
fi
echo "planted (display core once, marker, report)"
