#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Writes the zips of scripts/zipfolder-guest.sh into OUTDIR:

  test.zip  a text, a folder with two files, a program with mode 0755 (in a
            folder the zip does not name) and a link, with Unix modes as
            Info-ZIP writes them;
  evil.zip  entries that try to leave the folder they are unpacked in
            ("../escape.txt", "/abs.txt", "sub/../../up.txt"), links out of
            the archive ("out" to "../../..", "abs-link" to "/boot/home")
            with a file under one of them ("out/x.txt"), a link that stays
            in ("fine-link" to "ok.txt"), and "bomb.bin": a megabyte of
            zeros whose headers say 100 bytes.

Usage: scripts/make-zipfolder-test.py OUTDIR
"""

import os
import struct
import sys
import zipfile


def add(archive, name, data, mode):
    info = zipfile.ZipInfo(name, (2026, 12, 7, 12, 0, 0))
    info.create_system = 3
    info.external_attr = mode << 16
    info.compress_type = zipfile.ZIP_DEFLATED
    archive.writestr(info, data)


def write_test(path):
    with zipfile.ZipFile(path, "w") as archive:
        add(archive, "readme.txt", "A zip opened as a folder.\n" * 40,
            0o100644)
        add(archive, "photos/", b"", 0o040755)
        add(archive, "photos/a.txt", "first\n" * 1000, 0o100644)
        add(archive, "photos/b.txt", "second\n" * 1000, 0o100644)
        add(archive, "tools/run.sh", "#!/bin/sh\necho hello\n", 0o100755)
        add(archive, "link-to-readme", "readme.txt", 0o120777)


def write_evil(path):
    # zipfile cleans names, so the hostile ones are written with a stand-in
    # of the same length and put back in the bytes afterwards.
    names = {b"QQ/escape.txt": b"../escape.txt", b"Qabs.txt": b"/abs.txt",
             b"sub/QQ/QQ/up.txt": b"sub/../../up.txt"}
    with zipfile.ZipFile(path, "w") as archive:
        add(archive, "ok.txt", "inside\n", 0o100644)
        for stand_in in names:
            add(archive, stand_in.decode(), "outside\n", 0o100644)
        add(archive, "out", "../../..", 0o120777)
        add(archive, "abs-link", "/boot/home", 0o120777)
        add(archive, "out/x.txt", "under a link\n", 0o100644)
        add(archive, "fine-link", "ok.txt", 0o120777)
        add(archive, "bomb.bin", b"\0" * 1000000, 0o100644)
    with open(path, "rb") as f:
        data = bytearray(f.read())
    for stand_in, name in names.items():
        assert data.count(stand_in) == 2
        data = data.replace(stand_in, name)
    # bomb.bin: 100 bytes in the local and the central header
    with zipfile.ZipFile(path) as archive:
        info = archive.getinfo("bomb.bin")
    struct.pack_into("<I", data, info.header_offset + 22, 100)
    central = data.find(b"PK\x01\x02")
    while central >= 0:
        length = struct.unpack_from("<H", data, central + 28)[0]
        if data[central + 46:central + 46 + length] == b"bomb.bin":
            struct.pack_into("<I", data, central + 24, 100)
            break
        central = data.find(b"PK\x01\x02", central + 4)
    else:
        raise SystemExit("no central header for bomb.bin")
    with open(path, "wb") as f:
        f.write(data)


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    os.makedirs(sys.argv[1], exist_ok=True)
    write_test(os.path.join(sys.argv[1], "test.zip"))
    write_evil(os.path.join(sys.argv[1], "evil.zip"))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
