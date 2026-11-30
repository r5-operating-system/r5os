#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
#
# Fetch AMD Display Core, unmodified, from the Linux stable tree at the
# pinned release. Only the display directory and the headers it needs are
# checked out (a sparse, blob-less clone). R5 keeps no copy of it in its own
# repository; this script and sources-dcn21.txt say exactly what is used.
#
#   distro/display/amd/fetch-dc.sh [target dir]   (default ~/src/linux-7.2.11)
#
# Licence of what is fetched: Display Core, DML, DMUB, bios_parser, the
# register headers and the atom/ObjectID headers carry AMD's MIT notice
# ("Permission is hereby granted ..."); drm_dp.h carries a permissive
# notice (Keith Packard); linux/hdmi.h an MIT-style notice. See
# docs/DISPLAY-CORE.md, "Licences". GPL files of the Linux tree are not
# compiled.
set -euo pipefail

TAG=v7.2.11
COMMIT=a2de78ee6ed8bf8cd99d177c74865a6e8c3cb6ea
URL=https://git.kernel.org/pub/scm/linux/kernel/git/stable/linux.git
DIR=${1:-$HOME/src/linux-7.2.11}

if [ ! -d "$DIR/.git" ]; then
	git clone --depth 1 --branch "$TAG" --filter=blob:none --sparse "$URL" "$DIR"
fi
cd "$DIR"
git sparse-checkout set --no-cone \
	"/drivers/gpu/drm/amd/display/" \
	"/drivers/gpu/drm/amd/include/*.h" \
	"/drivers/gpu/drm/amd/include/asic_reg/dcn/dcn_1_0_*" \
	"/drivers/gpu/drm/amd/include/asic_reg/dcn/dcn_2_0_0_*" \
	"/drivers/gpu/drm/amd/include/asic_reg/dcn/dcn_2_1_0_*" \
	"/drivers/gpu/drm/amd/include/asic_reg/dce/" \
	"/drivers/gpu/drm/amd/include/asic_reg/gmc/gmc_8_*" \
	"/drivers/gpu/drm/amd/include/asic_reg/clk/" \
	"/drivers/gpu/drm/amd/include/asic_reg/dpcs/" \
	"/drivers/gpu/drm/amd/include/asic_reg/mmhub/mmhub_1_0_*" \
	"/drivers/gpu/drm/amd/include/asic_reg/mmhub/mmhub_2_0_0_*" \
	"/drivers/gpu/drm/amd/include/asic_reg/mmhub/mmhub_9_1_*" \
	"/drivers/gpu/drm/amd/include/asic_reg/nbio/" \
	"/drivers/gpu/drm/amd/include/asic_reg/mp/" \
	"/drivers/gpu/drm/amd/include/ivsrcid/" \
	"/drivers/gpu/drm/amd/amdgpu/ObjectID.h" \
	"/include/drm/" \
	"/include/linux/hdmi.h" \
	"/COPYING" "/LICENSES/"

have=$(git rev-parse HEAD)
if [ "$have" != "$COMMIT" ]; then
	echo "fetch-dc: $DIR is at $have, expected $COMMIT ($TAG)" >&2
	exit 1
fi
echo "fetch-dc: $DIR at $TAG ($COMMIT)"
