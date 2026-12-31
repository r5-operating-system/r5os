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

HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path.home() / "r5os/haiku")
SOURCE = pathlib.Path(__file__).resolve().parents[1] / "distro" / "rest"
# R5 programs that Haiku does not have: their folder is made here. Every
# other folder must already be in the Haiku tree.
NEW_DIRECTORIES = (
    "src/apps/recovery",
    # the on-screen level from air/OS (docs/design/AIROS-G6-KEYS.md)
    "headers/private/osd",
    "src/servers/osd",
    "src/servers/osd/icons",
    # air/OS def4410: the _FORTIFY_SOURCE wrappers
    "headers/posix/fortify",

    # air/OS e665313: the VirtIO serial driver
    "src/add-ons/kernel/drivers/misc/virtio_console",

    # what a finger on a touch screen does (docs/design/TOUCH.md)
    "src/add-ons/input_server/filters/touch",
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
        # A sidecar <file>.license names the licence of a file from someone
        # else (REUSE); it is for this repository, not for the build tree.
        if path.suffix == ".license":
            continue
        relative = path.relative_to(SOURCE)
        destination = HAIKU / relative
        if not destination.parent.is_dir():
            raise SystemExit(f"missing {destination.parent}")
        data = path.read_bytes()
        # A binary file (a flattened BMessage such as shortcuts_settings has
        # NUL bytes) is copied as it is; text gets LF line ends.
        binary = b"\0" in data
        if not binary:
            data = data.replace(b"\r\n", b"\n").replace(b"\r", b"\n")
        current = b""
        if destination.is_file():
            current = destination.read_bytes()
            if not binary:
                current = current.replace(b"\r\n", b"\n").replace(b"\r", b"\n")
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
