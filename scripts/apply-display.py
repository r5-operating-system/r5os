#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
"""Copy libr5display (distro/display) into the Haiku tree and add both
libraries to the images. docs/DISPLAY-CORE.md.

AMD Display Core itself is not in this repository: distro/display/amd/
fetch-dc.sh fetches it (default ~/src/linux-7.2.11, or R5_DC_ROOT). This
script writes dc-sources.jam, which tells jam where it is and which files
to build (amd/sources-dcn21.txt). A missing source fails the apply.
"""
from __future__ import annotations

import os
import pathlib
import shutil
import sys

HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path.home() / "r5os/haiku")
ROOT = pathlib.Path(__file__).resolve().parents[1]
SRC = ROOT / "distro" / "display"
DC_ROOT = pathlib.Path(os.environ.get("R5_DC_ROOT",
    str(pathlib.Path.home() / "src" / "linux-7.2.11")))
DC_INCLUDE_DIRS = (
    "dc/inc dc/inc/hw dc/clk_mgr dc/hwss dc/resource dc/dsc dc/optc dc/dpp "
    "dc/hubbub dc/dccg dc/hubp dc/dio dc/dwb dc/hpo dc/mmhubbub dc/mpc dc/opp "
    "dc/pg dc/soc_and_ip_translator dc/link dc/link/hwss dc/link/protocols "
    "dc/link/accessories modules/inc modules/freesync modules/color "
    "modules/info_packet modules/power dmub/inc modules/hdcp dc/dml2_0 "
    "dc/dml2_0/dml21/src/dml2_core dc/dml2_0/dml21/src/dml2_mcg "
    "dc/dml2_0/dml21/src/dml2_dpmm dc/dml2_0/dml21/src/dml2_pmo "
    "dc/dml2_0/dml21/src/dml2_standalone_libraries dc/dml2_0/dml21/src/inc "
    "dc/dml2_0/dml21/inc dc/dml2_0/dml21").split()


def insert_once(path: pathlib.Path, anchor: str, line: str, tag: str) -> None:
    text = path.read_text(encoding="utf-8")
    if line in text:
        print(f"already {path.name} ({tag})")
        return
    if anchor not in text:
        raise SystemExit(f"pattern not found in {path} ({tag})")
    path.write_text(text.replace(anchor, anchor + line, 1), encoding="utf-8")
    print(f"patched {path.name} ({tag})")


def main() -> None:
    if not HAIKU.is_dir():
        raise SystemExit(f"haiku tree not found: {HAIKU}")
    disp = DC_ROOT / "drivers" / "gpu" / "drm" / "amd" / "display"
    sources = (SRC / "amd" / "sources-dcn21.txt").read_text().split()
    missing = [s for s in sources if not (disp / s).is_file()]
    if missing:
        raise SystemExit(f"AMD Display Core not found in {DC_ROOT} ({missing[0]}"
            f" and {len(missing) - 1} more): run distro/display/amd/fetch-dc.sh")

    dest = HAIKU / "src" / "libs" / "r5display"
    if dest.exists():
        shutil.rmtree(dest)
    dest.mkdir(parents=True)
    shutil.copy2(SRC / "Jamfile", dest / "Jamfile")
    for name in ("r5_display.c", "r5_display_kernel.c"):
        shutil.copy2(SRC / "lib" / name, dest / name)
    shutil.copytree(SRC / "amd" / "dm", dest / "amd" / "dm")
    shutil.copytree(SRC / "amd" / "compat", dest / "amd" / "compat")
    shutil.copy2(SRC / "amd" / "Jamfile", dest / "amd" / "Jamfile")
    print("copied distro/display to src/libs/r5display")

    # Deeper directories first: jam takes a file name from the first
    # SEARCH_SOURCE directory that has it (dc/link/hwss before dc/link).
    dirs = sorted({str(pathlib.PurePosixPath(s).parent) for s in sources},
        key=lambda d: (-d.count("/"), d))
    names = [pathlib.PurePosixPath(s).name for s in sources]
    if len(set(names)) != len(names):
        raise SystemExit("two Display Core sources share a file name")
    jam = ["# Written by scripts/apply-display.py; do not edit.",
        f"R5_DC_ROOT = {DC_ROOT} ;",
        "R5_DC_DIRS ="] + ["\t" + d for d in dirs] + ["\t;",
        "R5_DC_INCLUDE_DIRS ="] + ["\t" + d for d in DC_INCLUDE_DIRS] + ["\t;",
        "R5_DC_SOURCES ="] + ["\t" + n for n in names] + ["\t;", ""]
    (dest / "amd" / "dc-sources.jam").write_text("\n".join(jam), encoding="utf-8")
    print(f"wrote dc-sources.jam ({len(names)} files from {DC_ROOT})")

    headers = HAIKU / "headers" / "private" / "r5display"
    headers.mkdir(parents=True, exist_ok=True)
    for name in ("R5Display.h", "R5DisplayAmd.h", "R5DisplayKernel.h"):
        shutil.copy2(SRC / "lib" / name, headers / name)
    print("copied the headers of libr5display to headers/private/r5display")

    # The accelerant for a card whose driver runs the screens in the kernel, and
    # the calls between the two.
    graphics = ROOT / "distro" / "graphics"
    accelerant = pathlib.PurePosixPath("src/add-ons/accelerants/r5_screen")
    if (HAIKU / accelerant).exists():
        shutil.rmtree(HAIKU / accelerant)
    shutil.copytree(graphics / accelerant, HAIKU / accelerant)
    calls = pathlib.PurePosixPath("headers/private/r5gpu/r5_screen_calls.h")
    (HAIKU / calls).parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(graphics / calls, HAIKU / calls)
    insert_once(HAIKU / "src" / "add-ons" / "accelerants" / "Jamfile",
        "SubDir HAIKU_TOP src add-ons accelerants ;\n",
        "SubInclude HAIKU_TOP src add-ons accelerants r5_screen ;\n",
        "r5_screen jam")

    insert_once(HAIKU / "src" / "libs" / "Jamfile",
        "SubDir HAIKU_TOP src libs ;\n",
        "SubInclude HAIKU_TOP src libs r5display ;\n", "r5display jam")

    for profile in ("regular", "minimum"):
        insert_once(HAIKU / "build" / "jam" / "images" / "definitions" / profile,
            "\t\t\tlibpackage.so\n",
            "\t\t\tlibr5display.so\n\t\t\tlibr5display_amd.so\n",
            "libr5display on " + profile)


if __name__ == "__main__":
    main()
