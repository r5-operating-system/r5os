#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Writes firmware.tsv: every firmware file for graphics cards that R5 takes
from linux-firmware, with its licence, size and SHA-256.

    make-list.py CLONE           write the list
    make-list.py CLONE --check   compare CLONE with the list, write nothing

CLONE is a checkout of linux-firmware at the version in pins.sh;
pack-gpu-firmware.sh makes one. A file is taken only when all of this holds:

- WHENCE, the list of linux-firmware itself, names it;
- its licence there is one of LICENCES. Any other licence stops the script when
  it stands above a file that R5 would take, so that a person reads it first;
- a card that R5 drives, or is going to drive, uses it (wanted()).
"""

import hashlib
import pathlib
import re
import sys

LIST = pathlib.Path(__file__).resolve().parent / "firmware.tsv"

# The licences that allow passing the files on, unchanged and with the notice.
LICENCES = {
    "LicenseRef-LICENSE.amdgpu": "LICENSE.amdgpu",
    "LicenseRef-LICENSE.radeon": "LICENSE.radeon",
    "LicenseRef-LICENSE.i915": "LICENSE.i915",
    "LicenseRef-LICENSE.xe": "LICENSE.xe",
    "MIT": "MIT",
}

# Not read, and no R5 driver asks for its file: the camera part of a chip.
SKIP_LICENCES = {"LicenseRef-LICENSE.amdisp"}

PACKAGES = {"amdgpu": "amd", "radeon": "amd", "i915": "intel", "xe": "intel"}

# Compute cards without a screen: Arcturus, Aldebaran and the later MI cards.
# And *_cap, for a card that is shared out to virtual machines.
AMD_LEFT_OUT = re.compile(
    r"arcturus_|aldebaran_|gc_9_4_[34]_|gc_9_5_0_|psp_13_0_(6|12|14|15)_"
    r"|sdma_4_4_|smu_13_0_(6|12|14)\.|vcn_(4_0_3|5_0_1|5_0_2)\.|.*_cap\.bin")

# GCN 1 and 2 are driven by amdgpu, with the files in amdgpu/.
RADEON_LEFT_OUT = re.compile(
    r"(tahiti|pitcairn|verde|oland|hainan|bonaire|kabini|kaveri|hawaii|mullins"
    r"|si58|banks_k_2)_", re.IGNORECASE)

# The versions that i915 of Linux 7.3.11 asks for first: gt/uc/intel_uc_fw.c,
# lines 90 to 143, and display/intel_dmc.c, lines 128 to 184. The DMC lets the
# screen part of the chip save power.
I915 = set("""
mtl_guc_70 dg2_guc_70 adlp_guc_70 tgl_guc_70 dg1_guc_70
tgl_guc_70.1.1 ehl_guc_70.1.1 icl_guc_70.1.1 cml_guc_70.1.1 kbl_guc_70.1.1
glk_guc_70.1.1 bxt_guc_70.1.1 skl_guc_70.1.1
mtl_huc_gsc dg2_huc_gsc tgl_huc dg1_huc
tgl_huc_7.9.3 ehl_huc_9.0.0 icl_huc_9.0.0 cml_huc_4.0.0 kbl_huc_4.0.0
glk_huc_4.0.0 bxt_huc_2.0.0 skl_huc_2.0.0
mtl_gsc_1
xe3lpd_3002_dmc xe3lpd_dmc xe2lpd_dmc bmg_dmc mtl_dmc adlp_dmc
dg2_dmc_ver2_08 adls_dmc_ver2_01 dg1_dmc_ver2_02 rkl_dmc_ver2_03
tgl_dmc_ver2_12 icl_dmc_ver1_09 glk_dmc_ver1_04 kbl_dmc_ver1_04
skl_dmc_ver1_27 bxt_dmc_ver1_07
""".split())

# A compute card, and the fans of one model of the Arc B series.
XE_LEFT_OUT = re.compile(r"cri_|fan_control_")


def fail(text):
    raise SystemExit(f"make-list.py: {text}")


def wanted(path):
    folder, name = path.split("/", 1)
    if folder == "amdgpu":
        return not AMD_LEFT_OUT.match(name)
    if folder == "radeon":
        return not RADEON_LEFT_OUT.match(name)
    if folder == "i915":
        return name.removesuffix(".bin") in I915
    return not XE_LEFT_OUT.match(name)


def rows(clone):
    """One row for each file, in a fixed order."""
    result = {}
    whence = (clone / "WHENCE").read_text(encoding="utf-8")
    for section in re.split(r"\n-{20,}\n", whence):
        entries = re.findall(r'^(File|RawFile|Link): "?([^"\n]+)"?$', section,
            re.MULTILINE)
        entries = [(kind, rest) for kind, rest in entries
            if "/" in rest and rest.split("/", 1)[0] in PACKAGES]
        if not entries:
            continue
        licences = set(re.findall(r"^SPDX-License-Identifier: (.+)$", section,
            re.MULTILINE))
        if len(licences) != 1:
            fail(f"{entries[0][1]}: {len(licences)} licences in one section")
        licence = licences.pop().strip()
        if licence in SKIP_LICENCES:
            continue
        for kind, rest in entries:
            path, _, target = rest.partition(" -> ")
            path = path.strip()
            if not re.fullmatch(r"[a-z0-9]+/[A-Za-z0-9_.-]+", path):
                fail(f"a strange name: {path!r}")
            if not wanted(path):
                continue
            if licence not in LICENCES:
                fail(f"{path}: nobody has read {licence} yet")
            if path in result:
                fail(f"{path} is in WHENCE twice")
            package = PACKAGES[path.split("/", 1)[0]]
            if kind == "Link":
                target = target.strip()
                if not re.fullmatch(r"[A-Za-z0-9_.-]+", target):
                    fail(f"{path}: a link to {target!r}")
                result[path] = (path, package, LICENCES[licence], "link", target)
                continue
            data = (clone / path).read_bytes()
            if not data:
                fail(f"{path} is empty")
            result[path] = (path, package, LICENCES[licence], str(len(data)),
                hashlib.sha256(data).hexdigest())
    for path, _, _, size, target in result.values():
        if size == "link" and f"{path.split('/')[0]}/{target}" not in result:
            fail(f"{path}: {target} is not in the list")
    missing = I915 - {path[5:-4] for path in result if path.startswith("i915/")}
    if missing:
        fail(f"not in linux-firmware: {' '.join(sorted(missing))}")
    return [result[path] for path in sorted(result)]


def main():
    arguments = [argument for argument in sys.argv[1:] if argument != "--check"]
    if len(arguments) != 1:
        raise SystemExit(__doc__)
    found = rows(pathlib.Path(arguments[0]))
    text = ("# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors\n"
        "# SPDX-License-Identifier: MIT\n"
        "# Written by make-list.py. That licence is of this list, not of the files.\n"
        "# file\tpackage\tlicence\tsize or link\tSHA-256 or what it links to\n"
        + "".join("\t".join(row) + "\n" for row in found))
    if "--check" in sys.argv:
        old = LIST.read_text(encoding="utf-8")
        if old != text:
            changed = set(old.splitlines()) ^ set(text.splitlines())
            fail("the files are not the ones of the list:\n"
                + "\n".join(sorted(changed)[:20]))
    else:
        LIST.write_text(text, encoding="utf-8", newline="\n")
    for package in ("amd", "intel"):
        sizes = [int(row[3]) for row in found
            if row[1] == package and row[3] != "link"]
        print(f"{package}: {len(sizes)} files, {sum(sizes)} bytes")


if __name__ == "__main__":
    main()
