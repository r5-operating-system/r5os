#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
"""Install R5 sudo and sudo_server from distro/sudo into the Haiku tree.

- Copies distro/sudo/{SudoProtocol.h,Sudo.cpp,SudoServer.cpp,EfiBootEntry.*,
  BootTry.*,Jamfile} to src/preferences/r5sudo, and SudoProtocol.h to
  headers/private/system/ so Installer and libr5admin can use the messages.
- SubIncludes src/preferences/r5sudo after r5security in src/preferences/Jamfile.
- Adds sudo to SYSTEM_BIN and sudo_server to SYSTEM_SERVERS in minimum & regular.
- Registers sudo_server in data/launch/system WITHOUT no_safemode so sudo
  works in Safe mode and over SSH.
"""
from __future__ import annotations

import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "haiku")
SRC = ROOT / "distro" / "sudo"

FILES = ("SudoProtocol.h", "Sudo.cpp", "SudoServer.cpp", "EfiBootEntry.h",
    "EfiBootEntry.cpp", "BootTry.h", "BootTry.cpp", "SudoServer.rdef",
    "Jamfile")


def install(source: pathlib.Path, dest: pathlib.Path) -> bool:
    if not source.is_file():
        raise SystemExit(f"missing {source}")
    dest.parent.mkdir(parents=True, exist_ok=True)
    data = source.read_bytes().replace(b"\r\n", b"\n")
    if dest.is_file() and dest.read_bytes() == data:
        return False
    dest.write_bytes(data)
    return True


def insert_once(path: pathlib.Path, anchor: str, line: str, tag: str) -> None:
    text = path.read_text(encoding="utf-8")
    if line in text:
        if text.count(line) != 1:
            raise SystemExit(f"{tag} is in {path} more than once")
        print(f"already {path.name} ({tag})")
        return
    if text.count(anchor) != 1:
        raise SystemExit(f"{tag} anchor not found once in {path}")
    path.write_text(text.replace(anchor, anchor + line, 1), encoding="utf-8",
        newline="\n")
    print(f"patched {path.name} ({tag})")


def main() -> int:
    if not HAIKU.is_dir():
        raise SystemExit(f"missing {HAIKU}")

    dest = HAIKU / "src/preferences/r5sudo"
    count = sum(1 for name in FILES if install(SRC / name, dest / name))
    print(f"copied {count} r5sudo files")

    install(SRC / "SudoProtocol.h",
        HAIKU / "headers/private/system/SudoProtocol.h")

    insert_once(
        HAIKU / "src/preferences/Jamfile",
        "SubInclude HAIKU_TOP src preferences r5security ;\n",
        "SubInclude HAIKU_TOP src preferences r5sudo ;\n",
        "r5sudo jam",
    )

    minimum = HAIKU / "build/jam/images/definitions/minimum"
    insert_once(
        minimum,
        "\tsu\n",
        "\tsudo\n",
        "sudo in minimum SYSTEM_BIN",
    )
    insert_once(
        minimum,
        "\tsyslog_daemon\n",
        "\tsudo_server\n",
        "sudo_server in minimum SYSTEM_SERVERS",
    )

    # Launch job in data/launch/system WITHOUT no_safemode (works in Safe mode
    # and over SSH).
    launch_block = (
        "\nservice x-vnd.R5OS-sudo_server {\n"
        "\tlaunch /system/servers/sudo_server\n"
        "}\n"
    )
    insert_once(
        HAIKU / "data/launch/system",
        "service x-vnd.Haiku-mount_server {\n\tlaunch /system/servers/mount_server\n}\n",
        launch_block,
        "sudo_server launch job",
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
