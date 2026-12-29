# shellcheck shell=bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The version of linux-firmware that the packages are made of. To take a newer
# one: change the tag and the commit, run pack-gpu-firmware.sh --new-list, and
# read the difference in firmware.tsv before it is committed.
# shellcheck disable=SC2034
FIRMWARE_URL=https://gitlab.com/kernel-firmware/linux-firmware.git
FIRMWARE_TAG=20261224
FIRMWARE_COMMIT=6569e83cfaab540272bc7ae4a28957a00e9f8d1a
FIRMWARE_REVISION=2
