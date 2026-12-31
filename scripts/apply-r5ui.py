#!/usr/bin/env python3
"""Public UI helpers. Idempotent copy into the Haiku tree."""
from __future__ import annotations

import pathlib
import shutil
import sys

HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path.home() / "r5os/haiku")
ROOT = pathlib.Path(__file__).resolve().parents[1]
SRC = ROOT / "distro" / "ui"
ADMIN_SRC = ROOT / "distro" / "admin"
ADMIN_FILES = ("Jamfile", "R5Admin.cpp", "R5Admin.h")
FILES = (
    "Jamfile",
    "libr5ui.rdef",
    "R5UI.cpp",
    "R5UI.h",
    "Card.cpp",
    "Card.h",
    "SidebarItem.cpp",
    "SidebarItem.h",
    "Sidebar.cpp",
    "Sidebar.h",
    "ActionCard.cpp",
    "ActionCard.h",
    "CardDrawing.cpp",
    "CardDrawing.h",
    "ChoiceCard.cpp",
    "ChoiceCard.h",
    "PageHeader.cpp",
    "PageHeader.h",
    "ScreenArrangement.cpp",
    "ScreenArrangement.h",
    "UserCard.cpp",
    "UserCard.h",
    "UserListItem.cpp",
    "UserListItem.h",
    "PasswordControl.cpp",
    "PasswordControl.h",
    "TextField.cpp",
    "TextField.h",
    "FieldFrame.cpp",
    "FieldFrame.h",
    "Note.cpp",
    "Note.h",
    "FirstStartWindow.cpp",
    "FirstStartWindow.h",
    "IconView.cpp",
    "R5IconView.h",
    "AccentButton.cpp",
    "AccentButton.h",
    "AdminLock.cpp",
    "AdminLock.h",
    "AdminLockProtocol.h",
    "DriverSettings.cpp",
    "WindowEffects.cpp",
    "WindowEffects.h",
    "ScreenScale.cpp",
    "RecentDate.cpp",
    "GraphicsCard.cpp",
    "TiltLevel.cpp",
    "TiltLevel.h",
    "AxisBar.cpp",
    "AxisBar.h",
    "CardStripItem.cpp",
    "CardStripItem.h",
    "CardStrip.cpp",
    "CardStrip.h",
    "Themes.cpp",
    "Themes.h",
    "R5ModernStyle.h",
    "ColorDots.cpp",
    "ColorDots.h",
    "ColorPicker.cpp",
    "ColorPicker.h",
    "SegmentedControl.cpp",
    "SegmentedControl.h",
    "ToolButton.cpp",
    "ToolButton.h",
    "SettingsWindow.cpp",
    "SettingsWindow.h",
    "AboutPanel.cpp",
    "AboutPanel.h",
    "SourceListView.cpp",
    "SourceListView.h",
    "SummaryListView.cpp",
    "SummaryListView.h",
    "ChromeView.cpp",
    "ChromeView.h",
    "RichTextView.cpp",
    "RichTextView.h",
    "ImageRuns.h",
    "FormatBar.cpp",
    "FormatBar.h",
    "OverlayScrollBar.cpp",
    "OverlayScrollBar.h",
    "OverlayScrollView.cpp",
    "OverlayScrollView.h",
    "ThinSlider.cpp",
    "ThinSlider.h",
)


def replace_once(path: pathlib.Path, old: str, new: str, tag: str) -> None:
    text = path.read_text(encoding="utf-8")
    if new in text:
        print(f"already {path.name} ({tag})")
        return
    if old not in text:
        raise SystemExit(f"pattern not found in {path} ({tag})")
    path.write_text(text.replace(old, new, 1), encoding="utf-8")
    print(f"patched {path.name} ({tag})")


def apply_r5ui(haiku: pathlib.Path | None = None) -> None:
    tree = haiku if haiku is not None else HAIKU
    if not tree.is_dir():
        raise SystemExit(f"haiku tree not found: {tree}")

    dest = tree / "src" / "preferences" / "r5ui"
    dest.mkdir(parents=True, exist_ok=True)
    for name in FILES:
        shutil.copy2(SRC / name, dest / name)
        print(f"copied {name}")

    headers = tree / "headers" / "os" / "interface"
    for name in ("R5UI.h", "Card.h", "SidebarItem.h", "Sidebar.h",
            "ActionCard.h", "ChoiceCard.h", "PageHeader.h", "ScreenArrangement.h",
            "UserCard.h", "UserListItem.h", "PasswordControl.h",
            "TextField.h", "Note.h",
            "R5IconView.h", "AccentButton.h", "AdminLock.h",
            "WindowEffects.h", "TiltLevel.h", "AxisBar.h",
            "CardStripItem.h", "CardStrip.h", "Themes.h",
            "ColorDots.h", "ColorPicker.h", "SegmentedControl.h",
            "ToolButton.h", "SettingsWindow.h", "AboutPanel.h",
            "SourceListView.h", "SummaryListView.h", "ChromeView.h",
            "RichTextView.h", "FormatBar.h", "OverlayScrollBar.h",
            "OverlayScrollView.h", "FirstStartWindow.h",
            "ThinSlider.h"):
        shutil.copy2(SRC / name, headers / name)
        print(f"copied {name} into the public headers")

    jamfile = tree / "src" / "preferences" / "Jamfile"
    r5ui_line = "SubInclude HAIKU_TOP src preferences r5ui ;\n"
    jam_text = jamfile.read_text(encoding="utf-8")
    if r5ui_line in jam_text:
        print(f"already {jamfile.name} (r5ui jam)")
    else:
        replace_once(
            jamfile,
            "SubInclude HAIKU_TOP src preferences settings ;\n",
            r5ui_line + "SubInclude HAIKU_TOP src preferences settings ;\n",
            "r5ui jam",
        )
    lib_line = "\t\t\tlibr5icons.so\n"
    lib_insert = "\t\t\tlibr5icons.so\n\t\t\tlibr5ui.so\n"
    for profile in ("regular", "minimum"):
        replace_once(
            tree / "build" / "jam" / "images" / "definitions" / profile,
            lib_line,
            lib_insert,
            "libr5ui.so on " + profile,
        )

    # libr5admin.so (distro/admin): admin requests with a sender the kernel
    # names. libr5ui, Login and bluetooth_server link it.
    admin_dest = tree / "src" / "preferences" / "r5admin"
    admin_dest.mkdir(parents=True, exist_ok=True)
    for name in ADMIN_FILES:
        shutil.copy2(ADMIN_SRC / name, admin_dest / name)
        print(f"copied admin/{name}")
    shutil.copy2(ADMIN_SRC / "R5Admin.h",
        tree / "headers" / "os" / "app" / "R5Admin.h")
    print("copied R5Admin.h into the public headers")
    admin_line = "SubInclude HAIKU_TOP src preferences r5admin ;\n"
    jam_text = jamfile.read_text(encoding="utf-8")
    if admin_line in jam_text:
        print(f"already {jamfile.name} (r5admin jam)")
    else:
        replace_once(jamfile, r5ui_line, admin_line + r5ui_line,
            "r5admin jam")
    for profile in ("regular", "minimum"):
        # 22 Nov 2026: other applies insert their libraries right after
        # libr5ui.so, so the pair below is gone on a second apply in the
        # same tree and libr5admin.so was added again; apply-power.py
        # then found its anchor twice. Check the line itself.
        definitions = tree / "build" / "jam" / "images" / "definitions" / profile
        if "\t\t\tlibr5admin.so\n" in definitions.read_text(encoding="utf-8"):
            print(f"already {definitions.name} (libr5admin.so on {profile})")
            continue
        replace_once(
            definitions,
            "\t\t\tlibr5ui.so\n",
            "\t\t\tlibr5ui.so\n\t\t\tlibr5admin.so\n",
            "libr5admin.so on " + profile,
        )


def main() -> None:
    apply_r5ui()


if __name__ == "__main__":
    main()
