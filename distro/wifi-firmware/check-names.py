#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Checks that every firmware file that iaxwifi200 can ask for is there.

    check-names.py FOLDER SOURCE...    FOLDER has the files
    check-names.py LIST.tsv SOURCE...  a list whose first column names them

SOURCE is if_iwxvar.h, which has the names, and if_iwx.c. A name that is spelled
out in the C file is found too. A missing file fails: that card would not start.
"""

import pathlib
import re
import sys


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    place = pathlib.Path(sys.argv[1])
    if place.is_dir():
        there = {file.name for file in place.iterdir() if file.stat().st_size > 0}
    else:
        there = {line.split("\t")[0].rpartition("/")[2]
            for line in place.read_text(encoding="utf-8").splitlines()
            if line.startswith("iaxwifi200/")}
    text = "".join(pathlib.Path(source).read_text(encoding="utf-8", errors="replace")
        for source in sys.argv[2:])
    # iwx-<radio>-<version> and iwx-<radio>.pnvm; not a printf format.
    names = set(re.findall(r'"(iwx-[A-Za-z0-9_-]+(?:-\d+|\.pnvm))"', text))
    if len(names) < 20:
        raise SystemExit(f"check-names.py: only {len(names)} names in the sources; "
            "are they written in another way now?")
    missing = sorted(names - there)
    if missing:
        raise SystemExit("check-names.py: not in the package: " + " ".join(missing))
    print(f"every card has its file: {len(names)} names")
    for name in sorted(there - names - {"iwx-license"}):
        print(f"  in the package, but no card asks for it: {name}")


if __name__ == "__main__":
    main()
