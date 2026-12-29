#!/usr/bin/env python3
"""Settings host and the Appearance module. Idempotent build-tool copy."""
from __future__ import annotations

import pathlib
import shutil
import sys

HAIKU = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "/home/nickr/r5os/haiku")
ROOT = pathlib.Path(__file__).resolve().parents[1]
SRC = ROOT / "distro" / "settings"
USERS = ROOT / "distro" / "users"

SOURCES = (
    "AppearanceNotify.h",
    "AntialiasingSettingsView.cpp",
    "AntialiasingSettingsView.h",
    "Colors.cpp",
    "Colors.h",
    "ColorsView.cpp",
    "ColorsView.h",
    "FakeScrollBar.cpp",
    "FakeScrollBar.h",
    "FontSelectionView.cpp",
    "FontSelectionView.h",
    "FontView.cpp",
    "FontView.h",
    "FontsModule.cpp",
    "LookAndFeelSettingsView.cpp",
    "LookAndFeelSettingsView.h",
    "WindowEffectsBox.cpp",
    "WindowEffectsBox.h",
    "HomeView.cpp",
    "HomeView.h",
    "Jamfile",
    "SoundModule.cpp",
    "SoundEventList.cpp",
    "SoundEventList.h",
    "PrintersModule.cpp",
    "PrintersPage.cpp",
    "PrintersPage.h",
    "PrintersWindows.cpp",
    "PrintersWindows.h",
    "HostName.cpp",
    "HostName.h",
    "RenameWindow.cpp",
    "RenameWindow.h",
    "settings_wallpaper.rdef",
    "settings_deskbar.rdef",
    "settings_tracker.rdef",
    "settings_theme.rdef",
    "settings_notifications.rdef",
    "settings_virtualmemory.rdef",
    "settings_archives.rdef",
    "settings_datatranslations.rdef",
    "settings_datetime.rdef",
    "settings_language.rdef",
    "settings_screensaver.rdef",
    "settings_shortcuts.rdef",
    "settings_power.rdef",
    "settings_information.rdef",
    "settings_about.rdef",
    "settings_whatsnew.rdef",
    "settings_credits.rdef",
    "settings_licenses.rdef",
    "settings_softwareupdate.rdef",
    "settings_display.rdef",
    "settings_wifi.rdef",
    "settings_connections.rdef",
    "settings_discovery.rdef",
    "settings_accounts.rdef",
    "settings_sound.rdef",
    "settings_keyboard.rdef",
    "settings_filetypes.rdef",
    "settings_mouse.rdef",
    "settings_touchpad.rdef",
    "settings_touchscreen.rdef",
    "settings_printers.rdef",
    "settings_online.rdef",
    "settings_bluetooth.rdef",
    "settings_gamecontrollers.rdef",
    "settings_fonts.rdef",
    "Settings.rdef",
    "SettingsApp.cpp",
    "SettingsFont.cpp",
    "SettingsFont.h",
    "SettingsIcon.cpp",
    "SettingsIcon.h",
    "overlay-prefs.hvif",
    "default_star.inc",
    "personalization_icon.inc",
    "touchpad_icon.inc",
    "touchscreen_icon.inc",
    "about_icons.inc",
    "AboutTextPage.h",
    "AboutModule.cpp",
    "WhatsNewModule.cpp",
    "CreditsModule.cpp",
    "LicensesModule.cpp",
    "SoftwareUpdateModule.cpp",
    "RepositoriesTab.cpp",
    "RepositoriesTab.h",
    "SettingsHost.cpp",
    "SettingsHost.h",
    "SettingsIndex.h",
    "SettingsIndex.rdef",
    "SettingsIndexApp.cpp",
    "SettingsManager.cpp",
    "SettingsManager.h",
    "SettingsMessages.h",
    "SettingsModule.h",
    "SettingsStorage.cpp",
    "SettingsStorage.h",
    "SettingsWindow.cpp",
    "SettingsWindow.h",
    "WallpaperModule.cpp",
    "GraphicsCardName.cpp",
    "GraphicsCardName.h",
    "InformationModule.cpp",
    "DisplayModule.cpp",
    "DisplayScreens.cpp",
    "DisplayScreens.h",
    "DeskbarModule.cpp",
    "TrackerModule.cpp",
    "ThemeModule.cpp",
    "NotificationsModule.cpp",
    "VirtualMemoryModule.cpp",
    "ArchivesModule.cpp",
    "DataTranslationsModule.cpp",
    "DateTimeModule.cpp",
    "LanguageModule.cpp",
    "ScreenSaverModule.cpp",
    "ShortcutsModule.cpp",
    "MouseModule.cpp",
    "TouchpadModule.cpp",
    "TouchscreenModule.cpp",
    "KeyboardModule.cpp",
    "ModifierKeysView.cpp",
    "ModifierKeysView.h",
    "FileTypesModule.cpp",
    "FileTypesViews.cpp",
    "FileTypesViews.h",
    "FileTypeListView.cpp",
    "FileTypeListView.h",
    "FileTypesShared.cpp",
    "AppTypesView.cpp",
    "AppTypesView.h",
    "PointingDevices.cpp",
    "PointingDevices.h",
    "PowerModule.cpp",
    "WiFiModule.cpp",
    "BluetoothModule.cpp",
    "GameControllersModule.cpp",
    "ConnectionsModule.cpp",
    "DiscoveryModule.cpp",
    "NetworkPage.cpp",
    "NetworkPage.h",
    "AccountsModule.cpp",
    "AccountDialogs.cpp",
    "AccountDialogs.h",
    "OnlineModule.cpp",
    "OnlinePage.cpp",
    "OnlinePage.h",
    "ServerLookup.cpp",
    "ServerLookup.h",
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


def copy_fonts() -> None:
    src = ROOT / "distro" / "fonts" / "manrope"
    dest = HAIKU / "data" / "system" / "data" / "settings" / "fonts"
    dest.mkdir(parents=True, exist_ok=True)
    for name in (
        "manrope-regular.ttf",
        "manrope-bold.ttf",
        "OFL.txt",
        "FONTLOG.txt",
    ):
        shutil.copy2(src / name, dest / name)
        print(f"copied font {name}")
    ui = HAIKU / "data" / "system" / "data" / "fonts" / "ttfonts"
    ui.mkdir(parents=True, exist_ok=True)
    for name in (
        "manrope-regular.ttf",
        "manrope-bold.ttf",
        "OFL.txt",
        "FONTLOG.txt",
    ):
        shutil.copy2(src / name, ui / name)
        print(f"copied ui font {name}")


def copy_sources() -> None:
    dest = HAIKU / "src" / "preferences" / "settings"
    dest.mkdir(parents=True, exist_ok=True)
    stale = dest / "AppearanceModule.cpp"
    if stale.is_file():
        stale.unlink()
        print(f"removed {stale.name}")
    for name in SOURCES:
        shutil.copy2(SRC / name, dest / name)
        (dest / name).touch()
        print(f"copied {name}")
    # The administrator lock is in libr5ui.so now (public AdminLock.h).
    # Remove the copies older runs put here, or they would shadow it.
    for name in ("AdminLock.cpp", "AdminLock.h", "AccountAdmin.h"):
        old = dest / name
        if old.is_file():
            old.unlink()
            print(f"removed old {name}")


def patch_jams() -> None:
    prefs_jam = HAIKU / "src" / "preferences" / "Jamfile"
    prefs_text = prefs_jam.read_text(encoding="utf-8")
    if "SubInclude HAIKU_TOP src preferences settings ;" in prefs_text:
        print(f"already {prefs_jam.name} (settings jam)")
    else:
        replace_once(
            prefs_jam,
            "SubInclude HAIKU_TOP src preferences users ;\n",
            "SubInclude HAIKU_TOP src preferences users ;\n"
            "SubInclude HAIKU_TOP src preferences settings ;\n",
            "settings jam",
        )
    replace_once(
        HAIKU / "build" / "jam" / "images" / "definitions" / "regular",
        "SYSTEM_PREFERENCES += Joysticks ;\n",
        "SYSTEM_PREFERENCES += Joysticks ;\n"
        "SYSTEM_PREFERENCES += Settings ;\n",
        "settings preference",
    )
    replace_once(
        HAIKU / "build" / "jam" / "images" / "definitions" / "minimum",
        "SYSTEM_ADD_ONS_SCREENSAVERS = ;\n",
        "SYSTEM_ADD_ONS_SCREENSAVERS = ;\n"
        "\n"
        "SYSTEM_ADD_ONS_SETTINGS = ;\n",
        "settings addon variable",
    )
    replace_once(
        HAIKU / "build" / "jam" / "images" / "definitions" / "minimum",
        "\t<preference>Tracker\n\tVirtualMemory\n] ;\n",
        "\t<preference>Tracker\n\tVirtualMemory\n\tSettings\n] ;\n",
        "settings on minimum",
    )
    replace_once(
        HAIKU / "build" / "jam" / "images" / "definitions" / "minimum",
        "SYSTEM_ADD_ONS_SETTINGS = ;\n",
        "SYSTEM_ADD_ONS_SETTINGS = ;\n"
        "SYSTEM_ADD_ONS_SETTINGS += settings_appearance ;\n",
        "settings addon on minimum",
    )
    # The Leaves screen saver draws the leaf of Haiku's logo (owner, 24 Dec 2026).
    replace_once(
        HAIKU / "build" / "jam" / "images" / "definitions" / "regular",
        "\tIFS\n\tLeaves\n\tMessage\n",
        "\tIFS\n\tMessage\n",
        "no Leaves screen saver",
    )
    regular = HAIKU / "build" / "jam" / "images" / "definitions" / "regular"
    # The split below turns this line into settings_fonts and settings_look;
    # inserting it again on a later apply left one more empty line each time.
    if "settings_fonts" not in regular.read_text(encoding="utf-8"):
        replace_once(
            regular,
            "\tSpider\n] ;\n",
            "\tSpider\n] ;\n"
            "\n"
            "SYSTEM_ADD_ONS_SETTINGS += settings_appearance ;\n",
            "settings addon list",
        )
    # The Settings add-ons, settings fonts and ui fonts are packaged by the
    # native build/jam/packages/Haiku in distro/desktop.
    # Look and Feel was merged into Theme; only settings_fonts stays.
    split = "SYSTEM_ADD_ONS_SETTINGS += settings_fonts ;\n"
    appearance = "SYSTEM_ADD_ONS_SETTINGS += settings_appearance ;\n"
    look_line = "SYSTEM_ADD_ONS_SETTINGS += settings_look ;\n"
    for rel in (
        "build/jam/images/definitions/regular",
        "build/jam/images/definitions/minimum",
    ):
        path = HAIKU / rel
        text = path.read_text(encoding="utf-8")
        if "settings_fonts" in text:
            updated = text.replace(appearance, "").replace(look_line, "")
            if updated != text:
                path.write_text(updated, encoding="utf-8")
                print(f"cleaned legacy addons from {path.name}")
            else:
                print(f"already {path.name} (fonts)")
            continue
        if appearance not in text:
            raise SystemExit(f"appearance addon line missing in {path}")
        path.write_text(text.replace(appearance, split, 1), encoding="utf-8")
        print(f"patched {path.name} (fonts)")


def main() -> None:
    if not HAIKU.is_dir():
        raise SystemExit(f"haiku tree not found: {HAIKU}")
    copy_sources()
    copy_fonts()
    patch_jams()
    # Settings links libr5icons.so. The settings SubInclude must exist first.
    import importlib.util
    spec = importlib.util.spec_from_file_location(
        "apply_icons", ROOT / "scripts" / "apply-icons.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    module.apply_icons(HAIKU)
    spec = importlib.util.spec_from_file_location(
        "apply_r5ui", ROOT / "scripts" / "apply-r5ui.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    module.apply_r5ui(HAIKU)


if __name__ == "__main__":
    main()
