#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# STAB_GUEST of the test of the Linux layer: the desktop is there, and
# scripts/linux-layer-root.sh does the rest.
echo "stab: start" > /dev/dprintf
: > /tmp/linux_layer_desktop
