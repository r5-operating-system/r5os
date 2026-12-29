#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Fail the build if R5 does not recognise the boot loader it just built.

r5_is_haiku_loader() (distro/storage/SystemCheck.cpp) knows a loader by a
text in its data. When that text leaves the loader, the Installer and the
update service take R5's own loader for the one of another system (#5930).
This reads the texts from that function and looks for them in the built
loaders. jam-r5-raw.sh runs it after every image build:

    python3 scripts/check-loader-mark.py [haiku/generated.x86_64]
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "distro/storage/SystemCheck.cpp"
BOOT = "objects/haiku/x86_64/release/system/boot"


def loader_marks(source: str) -> list[bytes]:
    """The strings of kLoaderMarks[], without its comments."""
    found = re.search(r"kLoaderMarks\[\] = \{(.*?)\n\t\};", source, re.S)
    if found is None:
        return []
    body = re.sub(r"//[^\n]*", "", found.group(1))
    return [mark.encode() for mark in re.findall(r'"([^"\\]+)"', body)]


def main() -> int:
    generated = (Path(sys.argv[1]) if len(sys.argv) > 1
                 else ROOT / "haiku/generated.x86_64")
    marks = loader_marks(SOURCE.read_text(encoding="utf-8"))
    if not marks:
        print(f"check-loader-mark: no kLoaderMarks[] in {SOURCE}")
        return 1
    # efi/haiku_loader.efi, bios_ia32/haiku_loader.bios_ia32, ...
    loaders = [path for path in sorted((generated / BOOT).glob(
                   "*/haiku_loader.*"))
               if path.name == f"haiku_loader.{path.parent.name}"]
    if not any(path.name == "haiku_loader.efi" for path in loaders):
        print(f"check-loader-mark: no EFI loader in {generated / BOOT}")
        return 1
    failed = False
    for path in loaders:
        data = path.read_bytes()
        if any(mark in data for mark in marks):
            print(f"ok loader mark: {path.name}")
            continue
        failed = True
        print(f"check-loader-mark: {path} holds none of the texts by which "
              "r5_is_haiku_loader() recognises a loader: "
              + ", ".join(repr(mark.decode()) for mark in marks))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
