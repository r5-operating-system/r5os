<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# The Deskbar menu: search, pinned apps, recent, All apps and the account

Status: design, 18 Dec 2026, with the owner's choices. **Built** in #5697 (19 Dec 2026, `distro/desktop/src/apps/deskbar/DeskbarMenuPanel.cpp`). Mockups are in `deskbar-menu/`: `menu.png` (all boards and the notes, from `menu.html`), and real-size pictures on R5 screenshots: `light-glass.png`, `light-allapps.png`, `dark.png`, `dark-allapps.png` (from the HTML files of the same name). `account-variants.html` keeps the account layouts that were tried and not chosen.

## What changes

Clicking the wave pebble opens the Deskbar menu. Today it is a classic Haiku menu: About R5, Find…, Show replicants handle, Show desktop, Mount, Settings, Deskbar preferences…, the Recent submenus, the folder submenus (Applications, Demos, Desktop applets, Games, Preferences), then Lock screen, Switch user…, Log out and Shut down.

The new menu is a panel with, from top to bottom:

1. A search field, "Search apps and settings", with the keyboard focus when the menu opens.
2. One row of six pinned apps.
3. "Recent": the last documents and apps together, newest first, at most five.
4. An "All apps" button in the accent colour.
5. The account card: the account picture; beside it the name, and under the name three small icons for Lock screen, Switch user… and Log out; at the right the power button.

Typing replaces 2 to 4 with the results. "All apps" replaces 2 to 4 with one A to Z list; the search field and the account card stay.

The Classic (Haiku) theme keeps Haiku's menu exactly as it is.

## Owner's choices (18 Dec 2026)

1. Content: search, pinned row, recent list, All apps, account and power. Nothing of the old menu stays as an item: About R5, Find…, Mount, Show desktop, Show replicants handle, Deskbar preferences…, the three Recent submenus and the folder submenus go. Settings is a pinned app; About R5 and Deskbar preferences are Settings pages that search finds.
2. Search finds apps (Applications, Demos, Games) and Settings pages. Results are grouped ("Apps", "Settings"); Enter opens the first.
3. Pinned: six apps, by default Settings, Tracker (Home), Aomi, Doubles, MediaPlayer, Writan. A game is part of the default set on purpose. Right-click an app in the pinned row, the list or the results to pin or unpin it.
4. Recent: one list of documents and apps, at most five. It follows the check boxes Desktop and Deskbar already has (Recent documents, Recent applications, and their counts). With both off the whole Recent part is gone from the menu (privacy). Recent folders stays a Classic setting. A new button "Clear recent items" on that page clears the lists.
5. All apps: Applications, Demos and Games in one A to Z list, with no folders. The folders stay on disk, because packages put their links there. Desktop applets join the list only when the new check box "Show desktop applets in All apps" on Desktop and Deskbar is on (off by default); search always finds them. Preferences are found through search, as Settings pages.
6. Account: the picture (40 at font 12), the name in bold beside it, cut with "…" and shown whole in a tooltip when it is long. Under the name, starting exactly under its first letter, the three icons, lighter than the text and close together. Power stays dark, at the right. The account sits on a card in a slightly darker gray. A guest gets "Log out Guest and delete files…" in place of Log out. Switch user… only appears when it does today (more than one account can sign in).
7. Sizes follow the Deskbar's Tracker row at font 12: text 12, list icons 20, rows 30 high (the Tracker row is 38, other R5 menus 26), All apps 34, width 300. Everything scales with the font like Deskbar (`R5Deskbar::Size()`).
8. Shape: square in the theme R5. In R5 Modern the panel has the Deskbar's 18 corners; the search field, the All apps button and the account card 7; a highlighted row 6.
9. Glass: frosted when the Deskbar's glass is on (`R5Deskbar::Glass()`), solid without the GPU compositor. Dark mode uses the Deskbar's own dark glass colour (`#161a22`, measured on a QEMU screenshot at about 91 % cover), so the menu and the Deskbar look like one surface. The light glass follows the Deskbar in the same way; the mockup's 62 % is only a guess.
10. Placement: beside the Deskbar with a small gap, top edges level, never over it.

## What exists and what is new

| Piece | Exists (use it) | New |
|---|---|---|
| Panel look, glass, dark, corners | `DeskbarMenu.cpp` already sets glass with `BAppearanceKit::set_view_glass()`; colours and radii in `DeskbarStyle.cpp` (`SurfaceColor()`, `Glass()`, `Dark()`, `WindowRadius()`, `HighlightRadius()`, `Size()`) | Today the menu is drawn opaque when the R5 menu style is on, so it matches its submenus (external review A6). The panel has no submenus, so it can use the glass. |
| Lock, switch, log out, power | `kLockSession`, `kSwitchUserSession`, `kLogoutSession`, `kShutdownSystem` and the rule for Switch user… in `DeskbarMenu.cpp` | The same messages from three icons and the power button. Power opens the existing Shut down / Restart choice. |
| Account picture | `r5_avatar_draw()` in libr5ui | none |
| Recent | `BRoster::GetRecentDocuments()` and `GetRecentApps()` in `DeskbarMenu.cpp`; the check boxes and counts on Desktop and Deskbar (`DeskbarModule.cpp`) | Merge the two lists by time. "Clear recent items" calls the registrar's existing clear requests (`BRoster::Private::ClearRecentDocuments()`, `ClearRecentFolders()`, `ClearRecentApps()`). |
| Open a Settings page | `r5_settings_open_page()` | none |
| App list | The Deskbar menu folders (`B_USER_DESKBAR_DIRECTORY` and the system ones, `LocalizedFolders.h`) | One sorted list from Applications, Demos, Games (and Desktop applets when switched on), plus links the person put at the top of their own menu folder. |
| Search field, list, results | `BTextControl`, `BListView` / `BOutlineListView`, the R5 menu row look | The panel itself: a window that opens beside the Deskbar and closes on a click outside, Escape, or after starting something. Keyboard: typing goes to search, arrows move through results, Enter starts, Escape closes. |
| Pinned apps | the Deskbar menu folders as the model | **New:** decision D1. |
| Find Settings pages from Deskbar | Settings compares `Name()`, `Description()` and `Keywords()` of each add-on (`distro/settings/ModuleAPI.md`) | **New:** decision D2. |
| Desktop and Deskbar page | `DeskbarModule.cpp` | "Clear recent items" and "Show desktop applets in All apps". The page must still fit 1030 by 610 at font 12 without a scroll bar. |

## Decided after the first draft (owner, 18 Dec 2026)

**D1. Pinned apps are a folder of links**, `~/config/settings/deskbar/pinned`, ordered by an `int32` attribute `R5:pin-order`. It is the BeOS way the Deskbar menu folders already work: the person can arrange it in Tracker, and "Edit in Tracker…" on Desktop and Deskbar opens the menu folders as before. The default set is created the first time Deskbar finds no folder; an empty folder stays empty (the person unpinned everything). Pinning makes a link; unpinning removes it.

**D2. Settings keeps an index of its pages.** Settings writes `~/config/cache/r5-settings/pages` (a flattened `BMessage`: per page the id, name, description and keywords, in the current language, plus the language and the newest add-on time) every time it has loaded its add-ons. `Settings --index` loads the add-ons without a window, writes the file and quits. A new libr5ui call reads it:

```
// Added 18 Dec 2026 (issue #5695). Find Settings pages whose name,
// description or keywords contain `query` (case-insensitive; NULL or ""
// returns every page). `results` gets one "id", "name" and "description"
// string per page, in list order. When the index is missing, in another
// language, or older than the newest Settings add-on, the call starts
// "Settings --index" in the background and answers from the old index
// (or with no pages). Returns B_OK, or B_BAD_VALUE for a NULL results.
status_t r5_settings_find_pages(const char* query, BMessage* results);
```

Deskbar never loads a Settings add-on.

**Mount (owner, 18 Dec 2026).** Right-clicking the Tracker (Home) pin shows Haiku's Mount menu (`BPrivate::MountMenu` from libtracker, as `DeskbarMountMenu` does today, with its Settings… item for Disk mount) next to Pin/Unpin. There is no other Mount entry in the panel; Tracker's own Mount menu on the desktop and in its windows stays, and removable disks keep mounting by themselves (Settings › Tracker › Disk mount).

**Account pictures (owner, 18 Dec 2026).** One libr5ui call, `r5_account_picture()`, gives the person's photo everywhere an account is shown: the Deskbar menu, Sign in, the lock screen, the administrator prompt, Settings › Accounts and the shared user card and list items. Without a photo they keep the People icon. Inside Login (uid 0) the call reads the picture file itself; it never asks Login.

Desktop and Deskbar tells the running Deskbar about the new check box with the message `'R5ap'` and a bool `"on"`, like its other Deskbar messages; Deskbar keeps the value in its own settings file.

## Not in this round

A Classic version of the new menu (the owner chose to keep Haiku's), a full-screen app grid, web search, files in search results (Find… stays in Tracker), and changes to the Deskbar itself.

## Testing

QEMU only, no stick: theme R5 and R5 Modern, light and dark, glass on and off, Classic unchanged; Recent with documents only, apps only and both off; Clear recent items; pin and unpin; search for an app, a demo, a game and a Settings page (Enter and the mouse); All apps with and without applets; Lock screen, Log out, Shut down; a guest; a long name; font 12.
