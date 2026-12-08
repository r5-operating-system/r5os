#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# IOMMU stick: plant the boot 1 kernel settings ("iommu true", every device
# in pass-through) into r5-os-anyboot.iso, with time stamps and a 4 MiB
# syslog, so a boot does not rotate into syslog.1. On the machine,
# iommu-check checks the boot and iommu-next writes boot 2 (the Wi-Fi card
# translated) and restarts. Run in WSL after the anyboot jam, before
# write-stick.py. Only for the stick image; main ships no such file.
#
#   --translate   plant boot 2 directly ("iommu_translate mt7922wifi" too)
set -eu
HAIKU=/home/nickr/r5os/haiku
IMG="$HAIKU/generated.x86_64/r5-os-anyboot.iso"
BFS="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/bfs_shell/bfs_shell"
STAGE=/tmp/iommu-plant
TRANSLATE=0
for option in "$@"; do
	case "$option" in
		--translate) TRANSLATE=1 ;;
		*) echo "plant FAIL: unknown option $option" >&2; exit 1 ;;
	esac
done
rm -rf "$STAGE"
mkdir -p "$STAGE"
printf 'syslog_time_stamps true\nsyslog_max_size 4M\niommu true\n' \
	> "$STAGE/kernel"
[ $TRANSLATE = 1 ] && printf 'iommu_translate mt7922wifi\n' >> "$STAGE/kernel"
"$BFS" --start-offset 6291456 "$IMG" <<EOT
mkdir myfs/home/config
mkdir myfs/home/config/settings
mkdir myfs/home/config/settings/kernel
mkdir myfs/home/config/settings/kernel/drivers
rm myfs/home/config/settings/kernel/drivers/kernel
cp :$STAGE/kernel myfs/home/config/settings/kernel/drivers/kernel
quit
EOT
# bfs_shell has no "put": read the file back and stop when it differs.
got=$("$BFS" --start-offset 6291456 "$IMG" <<EOT 2>/dev/null
cat myfs/home/config/settings/kernel/drivers/kernel
quit
EOT
)
for line in $(tr ' ' '_' < "$STAGE/kernel"); do
	if ! printf '%s\n' "$got" | tr ' ' '_' | grep -q -- "$line"; then
		echo "plant FAIL: $line is not in the image's kernel settings" >&2
		exit 1
	fi
done
if [ $TRANSLATE = 1 ]; then
	echo "planted (boot 2: Wi-Fi translated)"
else
	echo "planted (boot 1: pass-through)"
fi
