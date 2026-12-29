#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Writes firmware.tsv: every firmware file for graphics cards that R5 takes
from linux-firmware, with its licence, size and SHA-256.

    make-list.py CLONE           write the list
    make-list.py CLONE --check   compare CLONE with the list, write nothing

CLONE is a checkout of linux-firmware at the version in pins.sh;
pack-gpu-firmware.sh makes one. Every file of the four folders is taken, also
the older versions and the cards that no R5 driver knows yet: the owner asked for
all of them (29 Dec 2026). Do not make a selection here. A licence that is not
one of LICENCES stops the script, so that a person reads it first. The one file
under SKIP_LICENCES is left out by the owner's choice.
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

# A licence with conditions of its own, for the camera part of one chip
# (isp_4_1_1.bin). The owner chose to leave it out (29 Dec 2026).
SKIP_LICENCES = {"LicenseRef-LICENSE.amdisp"}

PACKAGES = {"amdgpu": "amd", "radeon": "amd", "i915": "intel", "xe": "intel"}


def fail(text):
    raise SystemExit(f"make-list.py: {text}")


def rows(clone):
    """One row for each file, in a fixed order."""
    result = {}
    left_out = set()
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
            left_out |= {rest.partition(" -> ")[0].strip() for _, rest in entries}
            continue
        for kind, rest in entries:
            path, _, target = rest.partition(" -> ")
            path = path.strip()
            if not re.fullmatch(r"[a-z0-9]+/[A-Za-z0-9_.-]+", path):
                fail(f"a strange name: {path!r}")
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
    # WHENCE could forget a file that is there.
    there = {f"{folder}/{file.name}" for folder in PACKAGES
        for file in (clone / folder).iterdir()}
    forgotten = there - set(result) - left_out
    if forgotten:
        fail(f"not in WHENCE: {' '.join(sorted(forgotten))}")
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
