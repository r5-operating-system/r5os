#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
"""Copy R5's own intel_extreme sources into the Haiku tree.

The kernel driver, the accelerant and their private header live in
distro/graphics/ (docs/design/INTEL-GPU-PLAN.md, step I1a). Step I1b adds
R5's copy of the Intel GART module (busses/agp_gart/intel_gart.cpp), which
binds Gen 8 and later GTT pages where the GPU reads them, and of the GART
bus manager (bus_managers/agp_gart/agp_gart.cpp), whose clear of a partly
reserved allocation goes through user_memset() under SMAP. Two files of
accelerants/common (the EDID and the mode list, also used by radeon_hd and
the EFI loader) are R5's copies since 23 Dec 2026. The Haiku files
keep their MIT header; R5 changes are marked with SPDX-Snippet and are MIT.
Each directory replaces the same directory in the Haiku tree, file by file.
Only copies: no string patches. A missing directory or file fails the apply.
"""
from __future__ import annotations

import pathlib
import shutil
import sys

DIRECTORIES = (
    "src/add-ons/kernel/drivers/graphics/intel_extreme",
    "src/add-ons/accelerants/intel_extreme",
    "headers/private/graphics/intel_extreme",
    "src/add-ons/accelerants/common",
    "src/add-ons/kernel/busses/agp_gart",
    "src/add-ons/kernel/bus_managers/agp_gart",
)

# Files that must be there; the build breaks without them.
REQUIRED = (
    "src/add-ons/kernel/drivers/graphics/intel_extreme/Jamfile",
    "src/add-ons/kernel/drivers/graphics/intel_extreme/intel_extreme.cpp",
    "src/add-ons/kernel/drivers/graphics/intel_extreme/driver.h",
    "src/add-ons/accelerants/intel_extreme/Jamfile",
    "src/add-ons/accelerants/intel_extreme/engine.cpp",
    "src/add-ons/accelerants/intel_extreme/hooks.cpp",
    "headers/private/graphics/intel_extreme/intel_extreme.h",
    "headers/private/graphics/intel_extreme/intel_extreme_devices.h",
    "src/add-ons/accelerants/common/decode_edid.c",
    "src/add-ons/accelerants/common/create_display_modes.cpp",
    "src/add-ons/accelerants/common/r5_mode_list.h",
    "src/add-ons/accelerants/common/r5_screens.cpp",
    "src/add-ons/accelerants/common/r5_screens.h",
    "src/add-ons/accelerants/common/Jamfile",
    "src/add-ons/accelerants/common/pci_card_name.cpp",
    "src/add-ons/accelerants/common/pci_card_name.h",
    "src/add-ons/kernel/busses/agp_gart/intel_gart.cpp",
    "src/add-ons/kernel/bus_managers/agp_gart/agp_gart.cpp",
)


def main() -> None:
    if len(sys.argv) != 2:
        raise SystemExit("usage: apply-intel-extreme.py <haiku-tree>")
    haiku = pathlib.Path(sys.argv[1]).resolve()
    root = pathlib.Path(__file__).resolve().parent.parent
    source_root = root / "distro" / "graphics"

    for relative in REQUIRED:
        if not (source_root / relative).is_file():
            raise SystemExit(f"missing R5 intel_extreme source: {relative}")

    count = 0
    for directory in DIRECTORIES:
        source_dir = source_root / directory
        if not source_dir.is_dir():
            raise SystemExit(f"missing R5 intel_extreme directory: {directory}")
        destination_dir = haiku / directory
        if not destination_dir.is_dir():
            raise SystemExit(f"Haiku tree has no {directory}")
        for source in sorted(source_dir.iterdir()):
            if not source.is_file():
                continue
            shutil.copyfile(source, destination_dir / source.name)
            count += 1
    print(f"copied {count} R5 intel_extreme files")


if __name__ == "__main__":
    main()
