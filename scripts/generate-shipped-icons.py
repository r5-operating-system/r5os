#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write distro/users/ShippedIcons.h: every application icon that R5 shipped
before 23 Dec 2026 (docs/design/MIME-OWN-CHANGES.md, section 3).

An account from before that day has old copies of the types of the programs
that were started. The sign-in that converts it must not take an old icon of
R5 for a choice of the person. This looks up all vector icons in every version
of every .rdef file in the history up to COMMIT, the change that brought new
icons to existing accounts (#5779). The list is complete: no account without a
base (mime_db_base) was made after it. Do not add later icons.

    python scripts/generate-shipped-icons.py           write the file
    python scripts/generate-shipped-icons.py --check   compare, status 1 if it differs

It needs the whole history (not a shallow clone).
"""
from __future__ import annotations

import hashlib
import pathlib
import re
import struct
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT = ROOT / "distro/users/ShippedIcons.h"
COMMIT = "ce1ec933d0"
B_VECTOR_ICON_TYPE = int.from_bytes(b"VICN", "big")

ICON = re.compile(rb"resource\s*(?:\([^)]*\))?\s*(?:vector_icon|#'VICN')\s*"
    rb"(?:array\s*)?\{([^}]*)\}")
HEX = re.compile(rb'\$"([0-9A-Fa-f\s]*)"')
SIGNATURE = re.compile(rb'resource\s*(?:\([^)]*\)\s*)?app_signature\s*'
    rb'"([^"]+)"')


def git(*arguments: str, data: bytes | None = None) -> bytes:
    return subprocess.run(["git", "-C", str(ROOT), *arguments], input=data,
        stdout=subprocess.PIPE, check=True).stdout


def rdef_blobs() -> list[str]:
    log = git("log", COMMIT, "-m", "--raw", "--no-abbrev", "--no-renames",
        "--format=", "--", "*.rdef", "*.rdef.in").decode()
    blobs = {line.split()[3] for line in log.splitlines() if line}
    return sorted(blob for blob in blobs if blob.strip("0"))


def icons() -> list[tuple[str, str]]:
    """(hash, signature), with "" for a file that has no signature."""
    batch = git("cat-file", "--batch",
        data="\n".join(rdef_blobs()).encode() + b"\n")
    found: set[tuple[str, str]] = set()
    position = 0
    while position < len(batch):
        end = batch.index(b"\n", position)
        size = int(batch[position:end].split()[2])
        text = batch[end + 1:end + 1 + size]
        position = end + size + 2
        signature = SIGNATURE.search(text)
        name = signature.group(1).decode().lower() if signature else ""
        for match in ICON.finditer(text):
            data = bytes.fromhex(b"".join(HEX.findall(match.group(1))).decode())
            if not data.startswith(b"ncif"):
                continue
            # as hash_of() in MimeDatabaseConversion.cpp
            digest = hashlib.sha256(struct.pack("<I", B_VECTOR_ICON_TYPE) + data)
            found.add((digest.hexdigest()[:16], name))
    # Without a signature it counts for every application.
    general = {value for value, name in found if not name}
    return sorted(entry for entry in found
        if not entry[1] or entry[0] not in general)


def header() -> str:
    lines = []
    for value, name in icons():
        signature = f'"{name}"' if name else "NULL"
        line = f'\t{{ "{value}", {signature} }},'
        if len(line) + 3 > 100:
            line = f'\t{{ "{value}",\n\t\t{signature} }},'
        lines.append(line)
    lines[-1] = lines[-1][:-1]
    return """/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Written by scripts/generate-shipped-icons.py. Do not edit.
 */
#ifndef SHIPPED_ICONS_H
#define SHIPPED_ICONS_H


// Every application icon that R5 shipped before 23 Dec 2026, as hash_of() in
// MimeDatabaseConversion.cpp. The signature is NULL when the file with the icon
// does not say which application it is for.
const struct {
	const char*	hash;
	const char*	signature;
} kShippedIcons[] = {
""" + "\n".join(lines) + """
};


#endif	// SHIPPED_ICONS_H
"""


def main() -> int:
    text = header()
    if "--check" in sys.argv[1:]:
        same = OUT.is_file() and OUT.read_text(encoding="utf-8") == text
        print(f"{OUT.name}: {'current' if same else 'differs'}")
        return 0 if same else 1
    OUT.write_text(text, encoding="utf-8", newline="\n")
    print(f"{OUT.name}: {text.count(chr(10) + chr(9) + '{')} icons")
    return 0


if __name__ == "__main__":
    sys.exit(main())
