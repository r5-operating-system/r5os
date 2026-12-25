# Settings modules

The Settings host loads a module without knowing how that module stores its page. A new module is an add-on. It does not require a change to the Settings window.

**Every Settings page is an add-on, one page per add-on** (owner, 25 Nov 2026). The Settings program itself holds only the window, Home, the list, search, the lock and the loader. Do not build a page into the program, and do not register a module from `SettingsApp.cpp`.

API version is `kSettingsApiVersion` in `SettingsModule.h`. It is 2. The host loads a module only when `settings_api_version()` returns that number. A module built for another version is skipped and reported in the syslog. Version 2 adds `CanApplyDefaults()` and `ApplyDefaults()` at the end of `SettingsModule`.

## Files

Put the module in its own directory and build it with the `Addon` rule. Install the binary in an add-ons directory named `Settings`:

- `/boot/system/add-ons/Settings`
- `/boot/system/non-packaged/add-ons/Settings`
- `~/config/add-ons/Settings`
- `~/config/non-packaged/add-ons/Settings`

`~` is the home of the account that runs Settings (`find_directory(B_USER_ADDONS_DIRECTORY)` and `B_USER_NONPACKAGED_ADDONS_DIRECTORY` in `SettingsManager.cpp`), `/boot/home/users/<name>` since 9 Dec 2026. A page there shows only in that account's Settings.

The pages of the image are in `/boot/system/add-ons/Settings`, in the regular and the minimum image alike:

| Add-on | Page | Source |
|---|---|---|
| `settings_accounts` | Users and accounts | `AccountsModule.cpp`, `AccountDialogs.cpp` |
| `settings_archives` | Archives | `ArchivesModule.cpp` |
| `settings_bluetooth` | Bluetooth | `BluetoothModule.cpp` |
| `settings_connections` | Connections | `ConnectionsModule.cpp`, `NetworkPage.cpp` |
| `settings_datatranslations` | Data translations | `DataTranslationsModule.cpp` |
| `settings_datetime` | Date and time | `DateTimeModule.cpp` (with R5's `NetworkTimeView.cpp`, `ntp.cpp`, `TimeZoneList.cpp` and Haiku's `TimeZoneListItem.cpp`, `TimeZoneListView.cpp`) |
| `settings_deskbar` | Desktop and Deskbar | `DeskbarModule.cpp` |
| `settings_discovery` | Discovery | `DiscoveryModule.cpp`, `NetworkPage.cpp` |
| `settings_display` | Display | `DisplayModule.cpp`, `DisplayScreens.cpp` |
| `settings_filetypes` | File types (links libtracker) | `FileTypesModule.cpp`, `FileTypesViews.cpp`, `FileTypeListView.cpp`, `FileTypesShared.cpp`, `AppTypesView.cpp` (with Haiku's `AttributeListView.cpp`, `AttributeWindow.cpp`, `DropTargetListView.cpp`, `ExtensionWindow.cpp`, `IconView.cpp`, `NewFileTypeWindow.cpp`, `PreferredAppMenu.cpp`, `ApplicationTypeWindow.cpp`, `MimeTypeListView.cpp`, `StringView.cpp`, `TypeListWindow.cpp` from FileTypes). Defaults works on the chosen type only: it removes the person's copy of that type, so the type as R5 ships it shows again; gray when the person's copy shows the same as the shipped type, when there is no copy, or when R5 does not ship the type |
| `settings_fonts` | Fonts | `FontsModule.cpp` |
| `settings_gamecontrollers` | Game controllers | `GameControllersModule.cpp`, `NetworkPage.cpp` |
| `settings_information` | Information | `InformationModule.cpp` |
| `settings_keyboard` | Keyboard (links libr5power and libtracker) | `KeyboardModule.cpp`, `ModifierKeysView.cpp` (with Haiku's `Keymap.cpp`, `KeyboardLayout.cpp`, `KeyboardLayoutView.cpp`, `StatusMenuField.cpp` from Keymap and `KeyboardSettings.cpp` from Input) |
| `settings_language` | Language and region | `LanguageModule.cpp` |
| `settings_mouse` | Mouse (links libtracker for the fold) | `MouseModule.cpp`, `PointingDevices.cpp` (with Haiku's `MouseSettings.cpp` from Input) |
| `settings_notifications` | Notifications | `NotificationsModule.cpp` |
| `settings_online` | Online accounts (`docs/design/MAIL.md`; regular image only) | `OnlineModule.cpp`, `OnlinePage.cpp`, `ServerLookup.cpp` |
| `settings_power` | Power | `PowerModule.cpp` |
| `settings_screensaver` | Screen saver (links libscreensaver; Power link from `NetworkPage.cpp`) | `ScreenSaverModule.cpp`, `NetworkPage.cpp` |
| `settings_printers` | Printers (docs/PRINTERS.md) | `PrintersModule.cpp`, `PrintersPage.cpp`, `PrintersWindows.cpp` |
| `settings_shortcuts` | Keyboard shortcuts | `ShortcutsModule.cpp` (with Haiku's `ShortcutsSpec.cpp`, `MetaKeyStateMap.cpp`) |
| `settings_softwareupdate` | Software update (under About R5, 13 Dec 2026; links libr5update, libr5admin, package, libcolumnlistview) | `SoftwareUpdateModule.cpp`, `RepositoriesTab.cpp` (with Haiku's `AddRepoWindow.cpp`, `RepoRow.cpp`, `TaskLooper.cpp`, `TaskTimer.cpp` and R5's `RepositoriesSettings.cpp` from Repositories) |
| `settings_sound` | Sound (links libr5media, media, game) | `SoundModule.cpp`, `SoundEventList.cpp` (with Sounds' `SoundFilePanel.cpp` and MediaPlayer's `PeakView.cpp`) |
| `settings_theme` | Theme | `ThemeModule.cpp`, `ColorsView.cpp` |
| `settings_touchpad` | Touchpad (only when a touchpad is present) | `TouchpadModule.cpp`, `PointingDevices.cpp` |
| `settings_touchscreen` | Touch screen (only when a touch screen or the pen of a display is present) | `TouchscreenModule.cpp`, `PointingDevices.cpp`, `DisplayScreens.cpp` |
| `settings_tracker` | Tracker (links libtracker for Disk mount and Network shares) | `TrackerModule.cpp` |
| `settings_virtualmemory` | Virtual memory | `VirtualMemoryModule.cpp` |
| `settings_wallpaper` | Wallpaper | `WallpaperModule.cpp` |
| `settings_wifi` | Wi-Fi | `WiFiModule.cpp` |

The Jamfile is `distro/settings/Jamfile`. `distro/desktop/build/jam/packages/Haiku` puts the add-ons in the package. `settings_fonts`, `settings_bluetooth` and `settings_gamecontrollers` still come in through `SYSTEM_ADD_ONS_SETTINGS`. A new page adds its row here, its `Addon` rule, its line in the package file, its file in `scripts/apply-settings.py`, and its icon in `module_icon()`.

A helper that several pages use, such as `SettingsFont.cpp` or `NetworkPage.cpp`, is compiled into each add-on that needs it. A helper for programs other than Settings goes in an R5 library (`docs/LIBR5.md`).

## Entry points

Both symbols are `extern "C"` and exported. They must not be inlined.

```cpp
extern "C" _EXPORT int32
settings_api_version()
{
	return kSettingsApiVersion;
}

extern "C" _EXPORT SettingsModule*
instantiate_settings_module()
{
	return new ExampleModule();
}
```

Include `SettingsModule.h` only. Do not include the Settings window or the host.

## Metadata

`Identifier()` is a stable id: letters, digits, `.`, `_`, and `-`, at most 64 characters. It is the file name under `~/config/settings/r5-settings/`. Two modules with the same id cannot both load.

`Category()` is a short id. The host already names `personalization`, `system`, `devices`, `network`, and `accounts`. Any other id is still listed, under that id as its label.

`Name()`, `Description()`, and `Keywords()` are what search compares. Search is case-insensitive.

`RequiresAdmin()` means Save is refused unless `SettingsContext::AdminChangeAllowed()` is true. That call is the existing administrator lock (`r5_admin_change_allowed`). A checkbox in the module is not the check. `SaveSettings()` must call `AdminChangeAllowed()` again before it writes a privileged value. Fonts and Look and Feel do not require an administrator.

A page where only some parts need the lock leaves `RequiresAdmin()` false and calls `r5_admin_enable_locked(control, usable, unlocked)` (`<AdminLock.h>`, `libr5ui.so`) for those parts when it gets `kMsgRefreshPage`. The window then shows its line about the lock, and a click on such a part opens the prompt. A page with `RequiresAdmin()` uses the same call for a control that is not always usable, also while the lock is closed: the window grays the rest, and marks whatever it finds enabled as waiting for the lock.

A page with `RequiresAdmin()` can have a part that is the person's own, as Scale and the choice of a screen on Display. The module then also inherits `SettingsPersonalPart` (`SettingsModule.h`, added 24 Dec 2026; the window finds it with `dynamic_cast`, so the API version stays 2). While the lock is closed the window does not gray a control for which `IsPersonalControl()` is true, enables Revert when `IsPersonalModified()` is true, and enables Defaults as `CanApplyDefaults()` says. It also calls `SaveSettings()`, `RevertSettings()` and `ApplyDefaults()` while the lock is closed, so these three must check `AdminChangeAllowed()` themselves and leave everything but the personal part alone.

`CanSave()` is false for a page that only opens an existing preference program. Those programs keep their own files. A page with `CanSave()` true is written as soon as the user changes it. The window calls `SaveSettings()` from `NotifyChanged()`. Do not wait for a Save button. There is none.

`CanApplyDefaults()` is true only when Defaults would change the page. `ApplyDefaults()` writes the factory setup. The window calls it from the Defaults button. Revert still calls `RevertSettings()`, which must restore the values from when the page was opened, including after an immediate save.

## The view

`CreateView()` returns a `BView`. The Settings window owns it and deletes it. The module must not delete it. Keep a non-owning pointer if the page has to update after Revert, and clear that pointer from the view's destructor.

The window keeps the view and shows it again. It makes a new one in one case: the system font or the scale changed after the page was made, and the module also inherits `SettingsRemadePage` (`SettingsModule.h`, added 25 Dec 2026, #5977; found with `dynamic_cast`, so the API version stays 2). Then:

1. The window waits while the page is in use: a text field on it has the focus, a mouse button is down, a menu of it is open, or Settings shows another window. It also waits while `CanRemakePage()` is false. Return false while the view does something that ends with it, such as a search, a test or a sign-in. The window asks again every two seconds and each time the page is shown.
2. It calls `SavePageState()`, deletes the view, and calls `CreateView()`. It does not call `LoadSettings()`, so what the module read when the page was opened stays. If the view holds the values for Revert, pass them on through `SavePageState()` and `RestorePageState()`.
3. It chooses the tab (a `BSegmentedControl` named "tabs"), the "More" switch (named "more switch") and the row of each `BListView` again, when they differ. A new page uses these names.

Inherit it when `CreateView()` works out sizes or pictures from `be_plain_font`. Most pages only add the class. Display and Fonts do not: they set their sizes again for `B_FONTS_UPDATED`, because the font changes while the person is clicking on them. A page without the class keeps the sizes it was made with.

Settings posts `kMsgPageArguments` (`SettingsMessages.h`, string array "args") to the page's view with what followed `--page <id>`, and with `--search <text>` when the page was opened from the list while Search had text. A page with tabs takes `--tab <name>`; a page ignores what it does not know.

Call `NotifyChanged()` after the user edits a value. The window then calls `SaveSettings()`. Keep the opened snapshot separate from that write, so `RevertSettings()` can put it back.

## Storage

`ReadSettings()` / `WriteSettings()` flatten one `BMessage` into `~/config/settings/r5-settings/<identifier>`. A missing file is `B_ENTRY_NOT_FOUND`; treat that as the defaults.

A page that replaces a preference the system already watches writes that existing file, and does not also keep a second copy. Notifications writes `~/config/settings/system/notifications`. Desktop and Deskbar messages the running Deskbar and does not write its settings file. Other new modules use `ReadSettings()` / `WriteSettings()`.

`LoadSettings()` copies the file into the module. The window calls it when the page is first opened, not when Settings starts. `SaveSettings()` writes it. `RevertSettings()` puts back the values from when the page was opened, including after an immediate save.

## Failure

Return a `status_t`. The window shows it. If `CreateView()` returns `NULL`, the window shows a short error and the rest of Settings stays open.

A module that fails to load does not stop the others. The syslog line starts with `settings:`.
