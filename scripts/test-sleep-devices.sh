#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The sleep in which the devices lose their power (S0ix with D3hot), in QEMU:
# docs/POWER.md, section 6. A q35 with an NVMe disk, a USB controller and a
# network card, each behind a port of PCI Express, and an AHCI disk. The guest's
# part is scripts/sleep-devices-root.sh, which says what is tested. Works on a
# copy of IMAGE, and stops only its own QEMU. Takes about ten minutes.
#
# Usage, in WSL: scripts/test-sleep-devices.sh IMAGE OUT [TESTS]
#   IMAGE  r5-os.image
#   OUT    a folder of your own for the copy and the logs
#   TESTS  what scripts/build-stability-tests.sh made
# Needs iasl. Returns 0 only when everything was as expected.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
if [ $# -lt 2 ]; then
	sed -n '/^# Usage/,/^# Needs/s/^# //p' "$0"
	exit 2
fi
STAB_SLEEP=devices \
STAB_SLEEP_SETTINGS="s0ix test;s0ix_devices true" \
STAB_ROOT=scripts/sleep-devices-root.sh \
STAB_GUEST=scripts/sleep-guest.sh \
STAB_FILES="" \
	exec python3 "$root/scripts/qemu-stability-tests.py" "$1" "$2" \
		"${3:-/home/nickr/r5os/stability-tests}"
