# Settings launchers: inventory

Step 1 of the 25 Nov 2026 decision (option C, issue #4615): a preference
program that a Settings page fully covers becomes a small launcher with the
same name and signature. It opens Settings on that page and quits. This file
is the inventory and the status per program.

Status (10 Dec 2026, Alpha 1): the nine programs marked "Launcher" below
are launchers. Each keeps its name, signature and icon, calls
`r5_settings_open_page("<id>")` and quits, also when it is started with
arguments or files, like AboutSystem (`AboutStub.cpp`). Its old window
sources are no longer built. Screen is not one yet (#5236, "Settings -
Display page covers the rest of Screen").

The launchers stay in `/boot/system/preferences`, but have no link in the
Deskbar Preferences menu (owner's go, 10 Dec 2026): `R5_SETTINGS_LAUNCHERS`
in `build/jam/packages/Haiku` (distro/desktop) filters them out of
`DESKBAR_PREFERENCES`. A program that becomes a launcher later is added to
that list. Screen and the programs without a page stay in the menu.

Sources compared: the program as built in the shared WSL tree
(`haiku/src/preferences/…`, with the R5 copies from `distro/`) and the pages
in `distro/settings/`. The comparison is by the controls and actions each
side offers (labels in the source), not by a run on R5.

## How Settings opens a page today

Settings can already open on a page from outside:

- command line: `Settings --page <id>`, also when Settings is already running
  (`SettingsApp::ArgvReceived`). Used today by NetworkStatus (`wifi`) and the
  Bluetooth page (`gamecontrollers`);
- message: `kMsgOpenPage` (`'r5sp'`) with the string `module`
  (`SettingsMessages.h`, private to Settings).

Page ids are the first column of `module_icon()` in `SettingsWindow.cpp`.

What a launcher still needs:

1. A launcher calls `r5_settings_open_page("<id>")` from `libr5ui.so`
   (added 25 Nov 2026, `docs/LIBR5.md`, "Open a Settings page") and quits.
   NetworkStatus and the Bluetooth view use the same call.
2. The id must be loaded. The Bluetooth page is an add-on that is missing in
   the minimum image; there the launcher would open Settings on Home. Settings
   should fall back to Home for an unknown id (to check), and a launcher for a
   page that is not in that image should not be installed there.
3. Settings itself needs nothing new: `--page <id>` and `kMsgOpenPage`
   already exist.
4. Messages sent to a running program by signature (see "Who starts it")
   reach nobody once the program is a launcher, because the launcher is never
   running. They are notifications only, so nothing breaks, but the matching
   Settings page does not get them either.

## Summary

| Program | Signature | Page id | Verdict | Status |
|---|---|---|---|---|
| Deskbar (preferences) | `application/x-vnd.Haiku-DeskbarPreferences` | `deskbar` | Fully covered → launcher, plus a Deskbar change | Launcher (10 Dec 2026) |
| Notifications | `application/x-vnd.Haiku-Notifications` | `notifications` | Fully covered → launcher | Launcher (10 Dec 2026) |
| VirtualMemory | `application/x-vnd.Haiku-VirtualMemory` | `virtualmemory` | Fully covered → launcher | Launcher (10 Dec 2026) |
| Appearance | `application/x-vnd.Haiku-Appearance` | `fonts` (or `look`) | Fully covered → launcher | Launcher, opens `fonts` (10 Dec 2026) |
| Backgrounds | `application/x-vnd.Haiku-Backgrounds` | `wallpaper` | Fully covered → launcher | Launcher (10 Dec 2026) |
| DataTranslations | `application/x-vnd.Haiku-DataTranslations` | `datatranslations` | Fully covered → launcher (keeps drop install) | Launcher (17 Dec 2026, #5651) |
| Time | `application/x-vnd.Haiku-Time` | `datetime` | Covered except the server list's Remove (lead) → launcher; keeps `Time --update` for the time sync at boot | Launcher (17 Dec 2026, #5666) |
| Locale | `application/x-vnd.Haiku-Locale` | `language` | Fully covered → launcher | Launcher (17 Dec 2026, #5655) |
| ScreenSaver | `application/x-vnd.Haiku-ScreenSaver` | `screensaver` | Fully covered → launcher (Turn off screen is on Power; no screen saver password) | Launcher (17 Dec 2026, #5662) |
| Shortcuts | `application/x-vnd.Haiku-Shortcuts` | `shortcuts` | Covered except key sets (owner left them out) → launcher | Launcher (17 Dec 2026, #5658) |
| Bluetooth (R5) | `application/x-vnd.Haiku-BluetoothPrefs` | `bluetooth` | Fully covered → launcher (regular image only) | Launcher (10 Dec 2026) |
| WiFi (R5) | `application/x-vnd.Haiku-WiFi` | `wifi` | Fully covered → launcher | Launcher (10 Dec 2026) |
| Screen | `application/x-vnd.Haiku-Screen` | `display` | Not yet | Open |
| Network | `application/x-vnd.Haiku-Network` | `connections` | Covered since the counters and Renegotiate (10 Dec 2026) | Launcher (10 Dec 2026) |
| Users and Accounts | (the program is gone, 30 Nov 2026) | `accounts` | The page is the only place. Its icon is Sign in (`application/x-vnd.Haiku-Login`) | Program removed |
| Printers | `application/x-vnd.Be-PRNT` | `printers` | Covered since #4725 (30 Nov 2026) and #5245 (Save to a file, 23 Dec 2026), except adding a serial printer (left out) | Launcher (10 Dec 2026, regular image only) |
| Input | `application/x-vnd.Haiku-Input` | `mouse` (also `touchpad`, `keyboard`) | Mouse and touchpad covered (17 Dec 2026, #5670), key repeat on Keyboard (18 Dec 2026, #5674) → launcher | Launcher, opens `mouse` (18 Dec 2026, #5674) |
| Keymap | `application/x-vnd.Haiku-Keymap` | `keyboard` | Covered except the font menu for the key labels and "Open…" of a keymap file elsewhere (owner left them out) → launcher | Launcher (18 Dec 2026, #5674) |
| FileTypes | `application/x-vnd.Haiku-FileTypes` | `filetypes` | Main window and Application types window covered (tabs File types and Apps) except "Same as…", File > Open… and the list settings (owner left them out); the windows for one file and one application stay → launcher for both windows | Launcher, keeps its file and application windows (18 Dec 2026, #5677) |
| Tracker | `application/x-vnd.Haiku-TrackerPreferences` | `tracker` | Covered since 13 Dec 2026 (tabs Windows, Desktop, Volume icons, Disk mount, Network shares); the program only opens the page | Launcher (13 Dec 2026); out of the Deskbar Preferences menu since 18 Dec 2026 |
| Repositories | `application/x-vnd.Haiku-Repositories` | `softwareupdate`, tab `repositories` | Covered by the Repositories tab of Software update (19 Dec 2026, #5702); Haiku's program took no arguments or drops | Launcher (19 Dec 2026, #5702; regular image only) |
| Sounds | see below | `sound` | Not yet: the page is only an "Open" button | Open |

Not a preference program, so no launcher: Theme (no separate program),
Information (About, `application/x-vnd.Haiku-About`; About R5 stays its own
program), Power (PowerStatus is a battery monitor and Deskbar item in
`/system/apps`, not a preference), Game controllers (Haiku's Joysticks is not
in the image; the icon is the Devices program, which stays).

Install path for all of them: `/boot/system/preferences/<Name>` (regular
image; the minimum image has Appearance, Backgrounds, Deskbar, Input, Keymap,
Network, Notifications, Screen, VirtualMemory, Settings, and not
Bluetooth, Sounds or Printers).

## Per program

### Deskbar (preferences) → `deskbar`

`/boot/system/preferences/Deskbar`. The program is already a launcher: its
`main()` only sends `kConfigShow` to Deskbar (`application/x-vnd.Be-TSKB`),
which opens Deskbar's own preferences window.

| Setting or action | Page |
|---|---|
| Sort applications by name, Tracker always first | yes |
| Show application expander, Expand new applications | yes |
| Hide application names, Icon size (Small–Large) | yes |
| Recent applications / documents / folders | yes |
| Edit in Tracker (menu folder) | yes |
| Always on top, Auto-raise, Auto-hide | yes |
| Location (where the bar sits) | yes (screen picture) |
| Revert, Defaults | yes |

Who starts it: the Deskbar menu item "Deskbar preferences…" (`DeskbarMenu.cpp`,
`kConfigShow` handled in `BarApp.cpp`), and the Preferences menu by name. Since
25 Nov 2026 `kConfigShow` opens the Settings page, and the Deskbar menu has a
Settings item. Verdict: fully covered. Two changes, not one: the
launcher (`DeskbarPreferences.cpp` opens Settings instead of sending
`kConfigShow`) and Deskbar's `kConfigShow` handler, which must open Settings
too, or the menu item still shows the old window.

Done (10 Dec 2026): `DeskbarLauncher.cpp` (in `distro/desktop/src/preferences/deskbar`)
opens the page itself; Deskbar's `kConfigShow` handler already did.

### Notifications → `notifications`

`/boot/system/preferences/Notifications`.

| Setting or action | Page |
|---|---|
| Enable notifications | yes |
| Window width | yes |
| Duration (timeout) | yes |
| Position, Follow Deskbar | yes (screen picture) |
| Applications list, Add, Remove, Mute | yes |
| Test notification | yes (sample after a change) |
| Revert, Defaults | yes |

Who starts it: the Preferences menu by name. No code in R5 starts it by
signature. Verdict: fully covered → launcher.

Done (10 Dec 2026): `NotificationsLauncher.cpp` in
`distro/desktop/src/preferences/notifications`. The R5 copies of the old
window (`PrefletWin.cpp`, `NotificationsView.cpp`) are gone.

### VirtualMemory → `virtualmemory`

`/boot/system/preferences/VirtualMemory`.

| Setting or action | Page |
|---|---|
| Enable virtual memory, confirm when turning off | yes |
| Automatic swap management, requested size | yes |
| Use volume (boot volume by default) | yes |
| Current swap, "takes effect on the next start" | yes |
| Revert, Defaults | yes |
| Alert when the settings file names a missing volume | yes (a line on the page, since 25 Nov 2026) |

Who starts it: the Preferences menu by name; the Information page uses only
its icon. Verdict: fully covered → launcher.

Done (10 Dec 2026): `VirtualMemoryLauncher.cpp`. The R5 copies of the
old window and its string patches in `apply-users.py` are gone.

### Appearance → `fonts`

`/boot/system/preferences/Appearance`.

| Setting or action | Page |
|---|---|
| Fonts: plain, bold, fixed, menu | yes |
| Colors, automatic secondary colors | yes |
| Look and feel: decorator, ControlLook, scroll bar arrows, About | yes |
| Antialiasing: type, hinting, filter strength | yes |
| Revert, Defaults | yes |

The page has more (R5 Modern, window effects). Who starts it: the Preferences
menu by name. Verdict: fully covered → launcher. Which page the launcher opens
(`fonts` is the Appearance page; `look` and `theme` share the icon) is the
owner's choice; `fonts` matches the program's first tab.

Done (10 Dec 2026): `AppearanceLauncher.cpp` opens `fonts`. The R5 copies
of `AppearanceWindow` and `LookAndFeelSettingsView` in `distro/desktop` are
gone; the Settings pages keep their own in `distro/settings`.

### Backgrounds → `wallpaper`

`/boot/system/preferences/Backgrounds`.

| Setting or action | Page |
|---|---|
| Image, Default / Other folder, Placement (Manual, Center, Scale, Tile) | yes |
| X and Y for Manual | yes |
| Colour picker | yes |
| Icon label outline | yes |
| Current workspace / All workspaces | yes |
| Preview, Apply, Revert | yes (applied at once) |

Who starts it: the Preferences menu by name; Screen's "Set background" button
(`ScreenWindow.cpp`, `kBackgroundsSignature`). Messages by signature to a
running Backgrounds: Tracker's desktop after a colour drop (`DeskWindow.cpp`),
Backgrounds to Screen (`UPDATE_DESKTOP_COLOR_MSG`). Those only reach a running
program. Since 25 Nov 2026 Tracker also sends the dropped colour to Settings,
where the Wallpaper and Display pages take it. Verdict: fully covered → launcher.

Done (10 Dec 2026): `BackgroundsLauncher.cpp`. Screen's "Set background"
and Tracker's Background add-on (a link to the program, started with the
folder as a ref) land on the Wallpaper page. The R5 copy of
`BackgroundsView` is gone.

### Bluetooth (R5) → `bluetooth`

`/boot/system/preferences/Bluetooth`, `distro/bluetooth/app`. The program and
the page show the same `BluetoothView` from `libr5bt.so`.

| Setting or action | Page |
|---|---|
| My devices, Disconnect, Forget | yes |
| Devices nearby, Pair, Scan | yes |
| Bluetooth on/off (administrator) | yes |
| Test buttons… (opens Game controllers) | yes |

Who starts it: the Bluetooth Deskbar item (`BluetoothDeskbar.cpp`,
`be_roster->Launch(BLUETOOTH_APP_SIGNATURE)`). Verdict: fully covered →
launcher, regular image only (the page is an add-on that only that image has).

Done (10 Dec 2026): `BluetoothApp.cpp` is the launcher. The Deskbar
item's "Bluetooth settings…" calls `r5_settings_open_page("bluetooth")`
directly. `bluetooth_server`'s old `DeskbarReplicant` still launches the
program by signature; it is no longer put in Deskbar, and the launcher
would open the same page.

### WiFi (R5) → `wifi`

`/boot/system/preferences/WiFi`, `distro/wifi/app`. Program and page show the
same `WiFiView` from `libr5wifi.so`. Who starts it: the Preferences menu by
name; NetworkStatus already opens `Settings --page wifi`. Verdict: fully
covered → launcher.

Done (10 Dec 2026): `WiFiLauncher.cpp`; `WiFiWindow` is gone. The old
program also took `kMsgWiFiSelectNetwork` and `kMsgWiFiJoinOther` by
signature ("requests from the WiFiStatus applet", air/OS). Nothing in R5
sends them: NetworkStatus opens the page, and the `WiFiView` on the page
handles both itself.

### Screen → `display`: not yet

`/boot/system/preferences/Screen`, R5 copy in `distro/rest/src/preferences/screen`.

| Setting or action | Page |
|---|---|
| Resolution, Colors, Refresh rate, Apply, keep or undo after 12 s | yes |
| Current workspace / All workspaces | yes |
| Workspace columns and rows | yes |
| Several screens (arrangement) | yes (more than the program) |
| Custom refresh rate ("Other…") | no |
| Brightness | partly (on the Power page) |
| Combine displays, Swap displays, Use laptop panel, Video format (TV out) | no (driver-specific options) |
| Display info: vendor, name, serial, dpi, frequency ranges | partly (name only) |
| Set background (opens Backgrounds) | no |
| VESA mode file when the driver is VESA | no |

Who starts it: the Preferences menu by name; Device Manager
(`DeviceModel.cpp`) for display devices; Haiku's Workspaces app
(`Workspaces.cpp`); Backgrounds sends it a colour update. Missing: custom
refresh rate, the driver options (combine, swap, laptop panel, TV), monitor
details, a link to Wallpaper, VESA settings, brightness on this page or a
pointer to Power.

### Network → `connections`

`/boot/system/preferences/Network`, R5 copy in `distro/rest/src/preferences/network`.
Settings splits it over Connections, Wi-Fi and Discovery.

| Setting or action | Page |
|---|---|
| Interfaces, on/off, status, link speed, hardware | yes |
| IPv4 and IPv6: automatic, static, off | yes |
| DNS servers and search domain | yes |
| Show network status in Deskbar | yes |
| Wi-Fi networks | yes (Wi-Fi page) |
| Hostname | yes (Discovery, Information) |
| Services: FTP, SSH, Telnet | yes (Discovery) |
| Sent / received counters, MAC address | yes (since 10 Dec 2026, the card on Connections) |
| Renegotiate | yes (since 10 Dec 2026); Haiku's button was a TODO and always gray |
| Profiles | not in R5's program: `ENABLE_PROFILES 0` in `NetworkWindow.cpp` |
| VPN, Dial-up (PPP) | not in R5's image: the `vpn` and `dialup` add-ons are not packaged (`add-ons Network\ Settings` in `build/jam/packages/Haiku` has IPv4, IPv6, DNS, Hostname, FTP, SSH and Telnet) |

Who starts it: NetworkStatus (`NetworkStatusView.cpp`, "Open network
preferences"), the Wi-Fi view (`WiFiView.cpp`, Advanced…), Device Manager
(only its icon, for the network group).

Done (10 Dec 2026, owner's go): Network is a launcher (`NetworkLauncher.cpp`)
that opens `connections`. The Connections card shows Sent and Received
(`BNetworkInterface::GetStats()`, as `InterfaceView`) and has Renegotiate:
`BNetworkInterface::AutoConfigure(AF_INET)` to net_server's admin port, as
`ifconfig <card> auto-config`, so it follows the lock. It is enabled when
the card is on and IPv4 is Automatic. net_server restarts only the family a
request names (DHCP for IPv4); before, a request for IPv4 also started SLAAC
and DHCPv6, even on a card whose IPv6 was manual or Off (#5240). The Wi-Fi view's Advanced… opens the page
directly; NetworkStatus still launches the program by signature and lands
on the page. `NetworkSettingsAddOn`, `IPAddressControl`,
`InterfaceAddressView`, `ServiceListItem` and `ServiceView`, which the
network_settings add-ons need, were in the program until 24 Dec 2026 and are
now in `libr5networksettings.so` (#5911). The window (`NetworkWindow.cpp` and the rest) and
its lock-bar patch in `apply-users.py` are gone.

### Users and Accounts → `accounts`

The program `/boot/system/preferences/Users` was removed on 30 Nov 2026. `distro/users` still holds `AccountAdmin` and `HomeLock`, which Login builds. The page icon is Sign in's people picture.

| Setting or action | Page |
|---|---|
| Account list, Add, Delete (keep or delete files), Disable/Enable | yes |
| Name, Email, Account type, Change password | yes |
| Choose picture | yes |
| Remove picture | yes (since 25 Nov 2026) |
| Guest sign-in, Shared folder | yes (page only) |

Who starts it: the Preferences menu by name. With Remove picture added on 25
Nov 2026 it can become a launcher.

### Printers → `printers`

`/boot/system/preferences/Printers` (regular image), R5 copy in
`distro/rest/src/preferences/printers`. The page (`PrintersPage.cpp`,
`PrintersWindows.cpp`, #4725) is a real page since 30 Nov 2026, not an Open
button.

| Setting or action | Page |
|---|---|
| Printer list, status | yes (cards, with ink and status) |
| Add a printer: found on the network or USB, or a network address by hand | yes |
| Add a Print To File printer (Haiku's transport menu) | yes, "Save to a file" by hand (#5245) |
| Add a Serial Port printer (Haiku's transport menu) | no (left out) |
| Remove, make default | yes (default per account) |
| Print test page | yes |
| Print jobs: cancel, restart | yes, plus Cancel all and Pause |
| Rename, change driver, details, printer web page | yes (not in Haiku's program) |

Who starts it: `run_select_printer_panel()` and `run_add_printer_panel()` in
libbe (Tracker's Add printer, print_addon_server's "no printer" question),
the print notifications and Discovery's Open Printers all open Settings with
`--page printers` themselves; the page never starts the program.

Done (10 Dec 2026, owner's go, option b): Printers is a launcher
(`PrintersLauncher.cpp`) that opens `printers`. Its window
(`PrintersWindow`, `AddPrinterDialog`, `PrinterListView`) is not built, and
the R5 copies of those files, the lock-bar patch in `apply-users.py` and the
AirPrint patch of `AddPrinterDialog.cpp` in `apply-zeroconf.py` are gone.
`JobListView` and `TestPageView` stay in that folder: the page builds them.

### Keymap → `keyboard`, Input → `mouse`

Done (18 Dec 2026, #5674): the Keyboard page has Keymap's keymap menu with
"Save as…", its keyboard drawing and drawing menu, the shortcut key switch,
the modifier keys and the dead keys, and Input's key repeat. Not on the page:
Keymap's font menu for the key labels and "Open…" of a keymap file outside
the two keymap folders. Keymap (`KeymapLauncher.cpp`) opens `keyboard`, Input
(`InputLauncher.cpp`) opens `mouse`; Input's mouse and touchpad parts are
the Mouse and Touchpad pages since 17 Dec 2026 (#5670). Both launchers are
in `distro/desktop/src/preferences` and are in `R5_SETTINGS_LAUNCHERS`. Their
window sources are not built; the pages build Keymap's `Keymap.cpp`,
`KeyboardLayout.cpp`, `KeyboardLayoutView.cpp` and `StatusMenuField.cpp`,
and Input's `MouseSettings.cpp` and `KeyboardSettings.cpp`. R5's copies of
Input's `InputMouse.cpp` and `SettingsView.*` (the pointer size slider) are
gone: the Mouse page has the pointer size. Keymap's catalog keeps all its
texts, because the page reads the names of the keymaps and drawings from it.

### FileTypes → `filetypes`

Done (18 Dec 2026, #5677): the File types page has two tabs. "File
types" has FileTypes' type list with a search, the icon, name,
description, extensions and preferred application of a type, and under
More the recognition rule, the extra attributes, "New file type…" and
"Delete file type". "Apps" has FileTypes' Application types window: the
apps, their information, Edit…, Open, Show in Tracker and "Remove
missing apps"; Edit… opens FileTypes' Application type window inside
Settings (owner, 18 Dec 2026: no separate FileTypes program in the
Deskbar). Not on the page: "Same as…", File > Open… (Tracker's "File
type…" does that) and the Settings menu (the icons are always shown, the
rule is under More).
FileTypes stays a program, because Tracker opens its windows for one file
and for one application (the "File type…" add-on, `FileTypes <file>`).
R5's `FileTypes.cpp` (`distro/rest/src/preferences/filetypes`) opens the
page in place of its main window (`r5_settings_open_page("filetypes")`;
`-type <type>` as `--page filetypes --type <type>`, `-apps` as
`--page filetypes --tab apps`), and quits when no window of its own is
open. It is in `R5_SETTINGS_LAUNCHERS`.

### Sounds → `sound`

Done (18 Dec 2026, #5679): the Sound page has Sounds' event list with the
sound menu, Play and "Other…" on its Sound effects tab, next to Output,
Input and App volume. Sounds (`SoundsLauncher.cpp`, signature
`application/x-vnd.Haiku-Sounds`) opens `sound` with `--tab effects`
and is in `R5_SETTINGS_LAUNCHERS`. Its window sources are not built; the
page builds its `SoundFilePanel.cpp` and a copy of its event list
(`distro/settings/SoundEventList.cpp`). `LegacyPages.cpp` is gone: Sounds
was its last row.

Media (`application/x-vnd.Haiku-Media`) is not a launcher. It stays a full
program for what the page does not have, and moved from Preferences to
Applications (`/boot/system/apps`, Deskbar > Applications). The page's
"Media…" button and the Deskbar speaker's "Media…" start it by signature.

## Programs without any page

E-mail, Media (an application since #5679): no Settings page,
so they stay as they are. Out of scope for this step. Repositories became a launcher on 19 Dec 2026 (#5702). Tracker preferences has had
the page `tracker` since 13 Dec 2026 and FileTypes the page `filetypes`
since #5677; both are launchers in `R5_SETTINGS_LAUNCHERS`.
