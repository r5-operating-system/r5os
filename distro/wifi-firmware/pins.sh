# shellcheck shell=bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The version of the package with the firmware of Intel's Wi-Fi cards. The tag
# is the linux-firmware release that the newest files come from. Each line of
# firmware.tsv names the commit of its own file, because linux-firmware no
# longer has some of the older ones in its newest release.
# shellcheck disable=SC2034
FIRMWARE_URL=https://gitlab.com/kernel-firmware/linux-firmware.git
FIRMWARE_TAG=20261224
FIRMWARE_COMMIT=6569e83cfaab540272bc7ae4a28957a00e9f8d1a
FIRMWARE_REVISION=1
