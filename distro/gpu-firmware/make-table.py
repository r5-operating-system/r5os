#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Writes the rows of the table that the Linux layer compares firmware with
(r5_firmware_list.cpp there), from firmware.tsv.

    make-table.py LIST OUTPUT

A name that is a link gets the SHA-256 of the file it links to.
"""

import pathlib
import re
import sys


def main():
    source, output = map(pathlib.Path, sys.argv[1:3])
    files, links = {}, {}
    for line in source.read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#"):
            continue
        name, _, _, size, last = line.split("\t")
        if size == "link":
            links[name] = name.rpartition("/")[0] + "/" + last
        else:
            files[name] = last
    for name, target in links.items():
        files[name] = files[target]
    for name, digest in files.items():
        if not re.fullmatch(r"[\w./-]+", name) \
                or not re.fullmatch(r"[0-9a-f]{64}", digest):
            raise SystemExit(f"{source}: cannot read the line of {name}")
    if not files:
        raise SystemExit(f"{source}: no files in it")
    rows = [f'\t{{"{name}",\n\t\t"{files[name]}"}},\n' for name in sorted(files)]
    head = ("/* SPDX-FileCopyrightText: 2026 R5 Operating System Contributors\n"
        " * SPDX-License-Identifier: MIT\n"
        " * Written by make-table.py. */\n")
    output.write_text(head + "".join(rows), encoding="utf-8", newline="\n")


main()
