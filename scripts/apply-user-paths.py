#!/usr/bin/env python3
"""Copy native find_directory sources into the Haiku tree. Idempotent."""
from __future__ import annotations

import pathlib
import shutil
import sys

HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path.home() / "r5os/haiku")
ROOT = pathlib.Path(__file__).resolve().parents[1]
SRC = ROOT / "distro" / "user-paths"

COPIES = (
    ("apps/midiplayer/MidiPlayerWindow.cpp", "src/apps/midiplayer/MidiPlayerWindow.cpp"),
    ("apps/midiplayer/MidiPlayerWindow.h", "src/apps/midiplayer/MidiPlayerWindow.h"),
    ("apps/poorman/PoorManApplication.cpp", "src/apps/poorman/PoorManApplication.cpp"),
    ("apps/poorman/PoorManPreferencesWindow.cpp", "src/apps/poorman/PoorManPreferencesWindow.cpp"),
    ("apps/poorman/PoorManWindow.cpp", "src/apps/poorman/PoorManWindow.cpp"),
    ("apps/poorman/constants.cpp", "src/apps/poorman/constants.cpp"),
    ("apps/poorman/constants.h", "src/apps/poorman/constants.h"),
    ("preferences/joysticks/JoyWin.cpp", "src/preferences/joysticks/JoyWin.cpp"),
    # Home layout (9 Dec 2026): no /boot/home defaults.
    ("apps/webpositive/Jamfile", "src/apps/webpositive/Jamfile"),
    ("apps/webpositive/SettingsKeys.cpp", "src/apps/webpositive/SettingsKeys.cpp"),
    # R5's bookmarks, in place of Haiku's.
    ("apps/webpositive/bookmarks/r5-site.rdef",
     "src/apps/webpositive/bookmarks/r5-site.rdef"),
    ("apps/webpositive/bookmarks/r5-book.rdef",
     "src/apps/webpositive/bookmarks/r5-book.rdef"),
    ("apps/webpositive/DownloadWindow.cpp",
     "src/apps/webpositive/DownloadWindow.cpp"),
    ("add-ons/radeon/Theater200.cpp",
     "src/add-ons/media/media-add-ons/radeon/Theater200.cpp"),
    ("add-ons/slideshowsaver/SlideShowSaver.cpp",
     "src/add-ons/screen_savers/slideshowsaver/SlideShowSaver.cpp"),
    ("add-ons/sshd/SSHServiceAddOn.cpp",
     "src/add-ons/network_settings/sshd/SSHServiceAddOn.cpp"),
    ("bin/multiuser/useradd.cpp", "src/bin/multiuser/useradd.cpp"),
    # Issue #5171: the fallback is the person's own home, not /boot/home.
    ("apps/mediaconverter/MediaConverterApp.cpp",
     "src/apps/mediaconverter/MediaConverterApp.cpp"),
    ("apps/mediaconverter/MediaConverterWindow.cpp",
     "src/apps/mediaconverter/MediaConverterWindow.cpp"),
    ("apps/packageinstaller/Jamfile", "src/apps/packageinstaller/Jamfile"),
    ("apps/packageinstaller/PackageItem.cpp",
     "src/apps/packageinstaller/PackageItem.cpp"),
    ("storage/mime/DatabaseLocation.h",
     "headers/private/storage/mime/DatabaseLocation.h"),
    ("storage/mime/database_support.cpp",
     "src/kits/storage/mime/database_support.cpp"),
    ("storage/mime/DatabaseLocation.cpp",
     "src/kits/storage/mime/DatabaseLocation.cpp"),
    ("storage/mime/DatabaseDirectory.cpp",
     "src/kits/storage/mime/DatabaseDirectory.cpp"),
    # An account keeps only its own changes (docs/design/MIME-OWN-CHANGES.md).
    ("storage/mime/DatabaseDirectory.h",
     "headers/private/storage/mime/DatabaseDirectory.h"),
    ("storage/mime/Database.cpp", "src/kits/storage/mime/Database.cpp"),
    ("storage/mime/AppMetaMimeCreator.cpp",
     "src/kits/storage/mime/AppMetaMimeCreator.cpp"),
    ("data/mime_db/application/x-vnd.haiku-virtual-directory",
     "src/data/mime_db/application/x-vnd.haiku-virtual-directory"),
)


def main() -> int:
    if not (HAIKU / "src").is_dir():
        raise SystemExit(f"haiku tree missing: {HAIKU}")
    for rel, dest_rel in COPIES:
        src = SRC / rel
        dest = HAIKU / dest_rel
        if not src.is_file():
            raise SystemExit(f"missing {src}")
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, dest)
        dest.touch()
        print(f"copied {rel} -> {dest}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
