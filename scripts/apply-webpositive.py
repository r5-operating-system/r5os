#!/usr/bin/env python3
"""Copy R5's WebPositive sources into the Haiku tree.

The Jamfile, SettingsKeys.cpp, DownloadWindow.cpp and the bookmarks are in
distro/user-paths and come from apply-user-paths.py.
"""
from __future__ import annotations

import pathlib
import shutil
import sys


def main() -> None:
    root = pathlib.Path(__file__).resolve().parents[1]
    haiku = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else root / "haiku")
    source = root / "distro" / "apps" / "webpositive"
    files = sorted(p for p in source.rglob("*") if p.is_file())
    if not files:
        raise SystemExit(f"no files in {source}")
    if not haiku.is_dir():
        raise SystemExit(f"haiku tree not found: {haiku}")
    for path in files:
        relative = path.relative_to(source)
        destination = haiku / relative
        # every one of these replaces a file of Haiku
        if not destination.is_file():
            raise SystemExit(f"missing {destination}")
        shutil.copyfile(path, destination)
        print(f"copied {relative.as_posix()}")


if __name__ == "__main__":
    main()
