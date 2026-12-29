#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""libr5online.so, the Online Accounts Kit (docs/LIBR5.md, "Online
accounts"; docs/design/MAIL.md). Idempotent copy of distro/online into the
Haiku tree, its Jam SubInclude and the image lists. Copy only, no string
patch of Haiku C++.

- distro/online (Jamfile, *.cpp, OnlinePrivate.h, OnlineAccounts.h,
  libr5online.rdef) ->
  src/libs/r5online, and
  OnlineAccounts.h in headers/os/net: libr5online.so, both images

Runs after apply-storage.py, whose lines it follows.
"""
from __future__ import annotations

import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "haiku")
SRC = ROOT / "distro" / "online"
FILES = ("Jamfile", "OnlineAccount.cpp", "OnlineAccounts.h",
    "OnlinePrivate.h", "ServerSignIn.cpp", "SignInRequest.cpp", "libr5online.rdef")


def copy_file(source: pathlib.Path, target: pathlib.Path) -> bool:
    data = source.read_bytes().replace(b"\r\n", b"\n")
    if target.is_file() and target.read_bytes() == data:
        return False
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(data)
    return True


def copy_sources() -> None:
    count = 0
    library = HAIKU / "src" / "libs" / "r5online"
    for name in FILES:
        if not (SRC / name).is_file():
            raise SystemExit(f"missing {SRC / name}")
        if copy_file(SRC / name, library / name):
            count += 1
    if copy_file(SRC / "OnlineAccounts.h",
            HAIKU / "headers" / "os" / "net" / "OnlineAccounts.h"):
        count += 1
    print(f"copied {count} online files")


def insert_after(path: pathlib.Path, anchor: str, line: str, tag: str) -> None:
    text = path.read_text(encoding="utf-8")
    if text.count(line) == 1:
        print(f"already {path.name} ({tag})")
        return
    if text.count(line) > 1:
        raise SystemExit(f"{path}: {line.strip()!r} appears {text.count(line)} times")
    if text.count(anchor) != 1:
        raise SystemExit(f"pattern not found once in {path} ({tag})")
    path.write_text(text.replace(anchor, anchor + line, 1), encoding="utf-8")
    print(f"patched {path.name} ({tag})")


def patch_jams() -> None:
    insert_after(HAIKU / "src" / "libs" / "Jamfile",
        "SubInclude HAIKU_TOP src libs r5storage ;\n",
        "SubInclude HAIKU_TOP src libs r5online ;\n", "r5online jam")
    definitions = HAIKU / "build" / "jam" / "images" / "definitions"
    for profile in ("regular", "minimum"):
        insert_after(definitions / profile, "\t\t\tlibr5storage.so\n",
            "\t\t\tlibr5online.so\n", "libr5online.so on " + profile)
    # The Settings page Online accounts (distro/settings, settings_online):
    # regular image only, the minimum image has no libmail.so and no
    # mail_daemon. After apply-settings.py, which adds settings_fonts.
    insert_after(definitions / "regular",
        "SYSTEM_ADD_ONS_SETTINGS += settings_fonts ;\n",
        "SYSTEM_ADD_ONS_SETTINGS += settings_online ;\n",
        "settings_online on regular")


def main() -> int:
    if not HAIKU.is_dir():
        raise SystemExit(f"missing {HAIKU}")
    copy_sources()
    patch_jams()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
