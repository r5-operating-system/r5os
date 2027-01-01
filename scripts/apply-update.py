#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""The R5 update service (docs/design/X1-TEST-UPDATER.md). Idempotent copy of
distro/update into the Haiku tree, its Jam SubIncludes, the image lists and
the launch job. Copy only, no string patch of Haiku C++.

- distro/update/lib (Jamfile, OfflineInstall.cpp, PackageRequirements.*,
  R5Update.*) -> src/libs/r5update, and
  R5Update.h in headers/os/app: libr5update.so, both images
- distro/update/server (Jamfile, *.cpp, *.h, log-files.inc) ->
  src/servers/r5update: update_service in SYSTEM_SERVERS, r5update in
  SYSTEM_BIN (minimum, so both images)
- the launch job x-vnd.R5OS-update_service in data/launch/system

Runs after apply-sudo.py and apply-storage.py, whose lines it follows.
"""
from __future__ import annotations

import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "haiku")
SRC = ROOT / "distro" / "update"

LIB_FILES = ("Jamfile", "OfflineInstall.cpp", "PackageRequirements.cpp",
    "PackageRequirements.h", "R5Update.cpp", "R5Update.h")
SERVER_FILES = ("Jamfile", "Channel.cpp", "Channel.h", "Install.cpp",
    "Install.h", "Loader.cpp", "Loader.h", "LogUpload.cpp", "LogUpload.h",
    "Recovery.cpp", "Recovery.h", "UpdateService.cpp", "log-files.inc", "r5update.cpp")

LAUNCH_ANCHOR = (
    "\nservice x-vnd.R5OS-sudo_server {\n"
    "\tlaunch /system/servers/sudo_server\n"
    "}\n"
)
LAUNCH_BLOCK = (
    "\nservice x-vnd.R5OS-update_service {\n"
    "\tlaunch /system/servers/update_service\n"
    "\tno_safemode\n"
    "}\n"
)


def copy_file(source: pathlib.Path, target: pathlib.Path) -> bool:
    if not source.is_file():
        raise SystemExit(f"missing {source}")
    data = source.read_bytes().replace(b"\r\n", b"\n")
    if target.is_file() and target.read_bytes() == data:
        return False
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(data)
    return True


def copy_sources() -> None:
    count = 0
    for name in LIB_FILES:
        count += copy_file(SRC / "lib" / name,
            HAIKU / "src" / "libs" / "r5update" / name)
    count += copy_file(SRC / "lib" / "R5Update.h",
        HAIKU / "headers" / "os" / "app" / "R5Update.h")
    for name in SERVER_FILES:
        count += copy_file(SRC / "server" / name,
            HAIKU / "src" / "servers" / "r5update" / name)
    print(f"copied {count} update files")


def insert_after(path: pathlib.Path, anchor: str, line: str, tag: str) -> None:
    text = path.read_text(encoding="utf-8")
    if text.count(line) == 1:
        print(f"already {path.name} ({tag})")
        return
    if text.count(line) > 1:
        raise SystemExit(f"{path}: {line.strip()!r} appears "
            f"{text.count(line)} times")
    if text.count(anchor) != 1:
        raise SystemExit(f"pattern not found once in {path} ({tag})")
    path.write_text(text.replace(anchor, anchor + line, 1), encoding="utf-8",
        newline="\n")
    print(f"patched {path.name} ({tag})")


def patch_jams() -> None:
    insert_after(HAIKU / "src" / "libs" / "Jamfile",
        "SubInclude HAIKU_TOP src libs r5storage ;\n",
        "SubInclude HAIKU_TOP src libs r5update ;\n", "r5update lib jam")
    insert_after(HAIKU / "src" / "servers" / "Jamfile",
        "SubInclude HAIKU_TOP src servers syslog_daemon ;\n",
        "SubInclude HAIKU_TOP src servers r5update ;\n", "r5update server jam")

    definitions = HAIKU / "build" / "jam" / "images" / "definitions"
    for profile in ("regular", "minimum"):
        insert_after(definitions / profile, "\t\t\tlibr5storage.so\n",
            "\t\t\tlibr5update.so\n", "libr5update.so on " + profile)
    minimum = definitions / "minimum"
    insert_after(minimum, "\tsudo_server\n", "\tupdate_service\n",
        "update_service in SYSTEM_SERVERS")
    insert_after(minimum, "\tsudo\n", "\tr5update\n", "r5update in SYSTEM_BIN")

    insert_after(HAIKU / "data" / "launch" / "system", LAUNCH_ANCHOR,
        LAUNCH_BLOCK, "update_service launch job")


def main() -> int:
    if not HAIKU.is_dir():
        raise SystemExit(f"missing {HAIKU}")
    copy_sources()
    patch_jams()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
