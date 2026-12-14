#!/usr/bin/env python3
"""Copy the remaining R5OS Haiku sources from distro/rest.

Packages, networking, accounts, About, and branding text. Jamfiles and
launch jobs stay in the older apply scripts. The original copyright and
license header stay. R5OS edits are the SPDX-Snippet blocks and are
MIT.
"""
from __future__ import annotations

import pathlib
import sys

HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "/home/nickr/r5os/haiku")
SOURCE = pathlib.Path(__file__).resolve().parents[1] / "distro" / "rest"
# R5 programs that Haiku does not have: their folder is made here. Every
# other folder must already be in the Haiku tree.
NEW_DIRECTORIES = (
    "src/apps/recovery",
    # air/OS def4410: the _FORTIFY_SOURCE wrappers
    "headers/posix/fortify",

    # air/OS e665313: the VirtIO serial driver
    "src/add-ons/kernel/drivers/misc/virtio_console",
)


def main() -> int:
    if not SOURCE.is_dir():
        raise SystemExit(f"missing {SOURCE}")
    if not HAIKU.is_dir():
        raise SystemExit(f"missing {HAIKU}")
    for relative in NEW_DIRECTORIES:
        (HAIKU / relative).mkdir(exist_ok=True)
    count = 0
    for path in sorted(SOURCE.rglob("*")):
        if not path.is_file():
            continue
        relative = path.relative_to(SOURCE)
        destination = HAIKU / relative
        if not destination.parent.is_dir():
            raise SystemExit(f"missing {destination.parent}")
        data = path.read_bytes().replace(b"\r\n", b"\n").replace(b"\r", b"\n")
        current = b""
        if destination.is_file():
            current = destination.read_bytes().replace(b"\r\n", b"\n").replace(b"\r", b"\n")
        if current == data:
            print(f"already {relative.as_posix()}")
        else:
            destination.write_bytes(data)
            print(f"copied {relative.as_posix()}")
        count += 1
    if count == 0:
        raise SystemExit(f"no files under {SOURCE}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
