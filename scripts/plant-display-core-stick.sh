#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
#
# Display Core stick (docs/DISPLAY-CORE.md): the usual stick settings
# (plant-m10-stick.sh: radeon_hd, syslog time stamps, a 4 MB syslog) plus
# the one-shot file radeon_hd_display_core_once, so the first start of the
# stick runs Display Core and every later start is the firmware scanout
# again. Run in WSL after the anyboot jam, before write-stick.py.
set -eu
HAIKU=/home/nickr/r5os/haiku
IMG="$HAIKU/generated.x86_64/r5-os-anyboot.iso"
BFS="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/bfs_shell/bfs_shell"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
STAGE=/tmp/display-core-plant

bash "$ROOT/scripts/plant-m10-stick.sh"

rm -rf "$STAGE"
mkdir -p "$STAGE"
printf 'display core: one start\n' > "$STAGE/radeon_hd_display_core_once"
"$BFS" --start-offset 6291456 "$IMG" <<EOT
rm myfs/home/config/settings/kernel/drivers/radeon_hd_display_core_once
rm myfs/home/config/settings/kernel/drivers/radeon_hd_display_core_marker
rm myfs/home/config/settings/kernel/drivers/radeon_hd_display_core_report
cp :$STAGE/radeon_hd_display_core_once myfs/home/config/settings/kernel/drivers/radeon_hd_display_core_once
quit
EOT
got=$("$BFS" --start-offset 6291456 "$IMG" <<EOT 2>/dev/null
cat myfs/home/config/settings/kernel/drivers/radeon_hd_display_core_once
quit
EOT
)
if ! printf '%s\n' "$got" | grep -q "display core: one start"; then
	echo "plant FAIL: radeon_hd_display_core_once is not in the image" >&2
	exit 1
fi
echo "planted (display core once)"
