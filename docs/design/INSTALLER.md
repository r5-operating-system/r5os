# R5 installer: design and technical design

**Built.** The installer (`distro/rest/src/apps/installer`, `distro/installcore`) came out with Alpha 1 on 11 Dec 2026, the recovery system is `distro/rest/src/apps/recovery`, and installing next to Windows followed on 14 and 23 Dec. This is the design of 7 Dec 2026; the mockup stays the specification. "Today" and "not built" below are of the date of their section.

The owner's choices of 23 Nov 2026 are in `docs/design/INSTALL-UPDATE.md`; the answers of 7 Dec 2026 below win where they differ (one is different: the layout). The mockup is `docs/design/installer-mockup/installer.html`: today's screens, every new screen, glass and Safe mode, the pill, the erase alert and the boot menu.

Every fact below carries a file. "Not found" means a search of `origin/main` at `9a9fd35ac33` found nothing; it does not mean it cannot exist.

## 0. The mockup is the specification (owner, 7 Dec 2026)

The installer is built **exactly as the mockup** `docs/design/installer-mockup/installer.html`, screen for screen. The owner accepts no differences.

- **What must match:** every screen and the order of the screens; every text, word for word, with its capitals and punctuation; the layout, sizes, spacing and alignment; the colours; square corners ("R5 (square)"); the glass panel and the Safe mode panel; the pill (top right, floating, its items and its menu); the pulsing pebble (100 % to 55 %, 1.6 s); the erase alert; the boot menu.
- **Every screen has a picture:** `docs/design/installer-mockup/screens/`, one PNG per screen in the normal look (glass, with a supported GPU and with Skia CPU alike) and in the Safe mode fallback; the list is in that folder's README. The picture and the HTML show the same; a screenshot of the code is compared with them.
- **What is not built:** the "Today" screens (they show the current installer), the "R5 Modern (round)" toggle (only to compare), and the gray bar with the buttons and the note at the top of the mockup page.
- **A difference is a stop, not a choice.** When the code cannot match the mockup (a control R5 cannot draw this way, a size that does not fit, a text that does not fit), the builder stops and asks the owner, with a screenshot next to the mockup. The builder never decides a difference on their own, also not a "small" one. An answer of the owner is added to this document and to the mockup, so the two stay the same.
- **Each step checks it.** Every PR of section 6 adds, for each screen it changes, a QEMU screenshot next to the same mockup screen (glass, and Safe mode for the plain panel). The lead compares them before the review. A difference that the owner has not approved means the PR is not done.
- **The mockup changes first.** A later change to the installer's look or texts goes into the mockup and this document first, with the owner's yes, and only then into the code.

## 1. Today

### What the user sees

1. The stick starts in FirstBootPrompt (`distro/rest/src/apps/firstbootprompt/BootPromptWindow.cpp`): "Welcome to R5 Operating System!", language, keymap, theme, and the buttons "Try R5" and "Install R5".
2. "Install R5" opens Haiku's Installer (`distro/rest/src/apps/installer`, an R5 copy of `haiku/src/apps/installer`). One window: a menu bar with **Tools**, a white logo strip with a status text, the pop-up menus **Install from:** and **Onto:**, the buttons **Set up partitions…** and **Begin** (`InstallerWindow.cpp:214-300`). Optional packages appear under "Show optional packages" once a target is chosen.
3. Without a BFS partition it says "No partitions have been found that are suitable for installation…" (`InstallerWindow.cpp:458`). **Set up partitions…** starts DriveSetup as a separate program; the Installer is gray until DriveSetup quits, then it scans again (`InstallerWindow.cpp:545-580`, `680-700`).
4. After the copy: "Installation completed. Boot sector has been written to '%s'…" and **Quit** or **Restart** (`InstallerWindow.cpp:511-530`).
5. **Tools** holds "Set up boot menu…" (BootManager, for BIOS), "Write boot sector" and "Install EFI loader ▸" with the EFI system partitions found (`InstallerWindow.cpp:260-274`).

### How the code works

| Part | Where | What it does |
|---|---|---|
| `InstallerApp` | `InstallerApp.cpp` | Opens the window; the R5 change returns to FirstBootPrompt only when Sign in is not up (`InstallerApp.cpp:101-109`) |
| `InstallerWindow` | `InstallerWindow.cpp` (1000 lines) | The one window: menus, status text, Begin/Stop, launches DriveSetup and BootManager, watches them with `B_SOME_APP_LAUNCHED`/`QUIT` |
| `WorkerThread` | `WorkerThread.cpp` (1115 lines in Haiku) | A `BLooper`. `ScanDisksPartitions()` fills the menus with `BDiskDeviceVisitor`s (`SourceVisitor`, `TargetVisitor`, `EFIVisitor`). `_PerformInstall()` mounts, checks space, copies, writes the boot sector, runs the finish step |
| Copy engine | `CopyEngine.cpp`, `UnzipEngine.cpp`, `ProgressReporter.cpp`, `BlockingQueue.h` | `CollectTargets()` then `Copy()` with a reader and a writer thread; `EntryFilter` skips paths; `ProgressReporter` gives bytes, items and time left |
| R5 changes | `WorkerThread.cpp` (SPDX snippets) | Keeps an existing `passwd`, `group` and `shadow` on the target (issue #68); skips the live marker `system/settings/r5-live-medium`. Until step 1 also the administrator prompt when not uid 0 and `sudo_server`'s `kMsgSudoFinishInstall` for ownership and `shadow`; both went with Haiku's install path (see section 15) |
| Finish | `WorkerThread::_LaunchFinishScript()` | `mkdir` of `system/cache/tmp` and `system/packages/administrative`, writes `FirstBootProcessingNeeded`, removes the Installer link from the Desktop (all through `system()`) |
| BIOS boot | `WorkerThread::_WriteBootSector()` | Runs `makebootable` on the target |
| UEFI boot | `WorkerThread::InstallEFILoader()` | Only from **Tools**: copies `/boot/system/haiku_loader.efi` to `EFI/BOOT/BOOTX64.EFI` on a chosen EFI partition, offers to rename an existing one. Adds no firmware boot entry |
| Partitioning | DriveSetup (`haiku/src/apps/drivesetup`) | A separate program: `DiskView` draws the partition bar, `PartitionListView` the table; changes go through `BDiskDevice`/`BPartition` (`PrepareModifications`, `CreateChild`, `Initialize`, `CommitModifications`) |

### Why it goes wrong (owner's answer 1: all four)

- Too technical: pop-up menus, a second program, a Tools menu.
- No next to Windows: shrinking a partition needs DriveSetup, and DriveSetup cannot shrink NTFS (the NTFS `resize` hook is `NULL`, `docs/design/INSTALL-UPDATE.md`).
- R5 often does not start after installing on UEFI: the EFI loader is copied only when the user picks it in Tools, and no entry goes into the firmware's boot list.
- It looks like Haiku, not like R5.

## 1a. The welcome screen (owner, 7 Dec 2026)

Design only. The welcome screen of the installation media (FirstBootPrompt, `distro/rest/src/apps/firstbootprompt/BootPromptWindow.cpp`) is the only way into the installer: the owner decided on 7 Dec 2026 that the installer starts only from "Install R5" here, and is hidden in Try R5 and on an installed system. So it gets the installer's look. Mockup screens `w1`, `w1l` and `w1m` in `installer-mockup/installer.html`, pictures in `installer-mockup/screens/`. Section 0 applies to them as to the installer's screens.

### Choices

| # | Topic | Choice |
|---|---|---|
| W1 | On the panel | Only the two choices. Language and keyboard leave the panel and are only in the pill. The theme menu is gone: the look of the live stick follows section 12 |
| W2 | Try R5 and Install R5 | Two choice cards side by side (`BAppearanceKit::BChoiceCard`, from the installer's step 1), each with an icon and a title, and **Next** at the bottom right |
| W3 | Pill and pebble menu | The installer's pill (language, keyboard, Wi-Fi, battery, clock, power). The pebble menu has Terminal and DriveSetup; "Try R5 without installing" is left out, because Try R5 is a card on this screen |
| W4 | Panel | The installer's panel (800 × 580 at font 12) and header. Next on Install R5 goes on to the installer's first screen in the same place, without a jump |
| W5 | Title | "Try or install R5", with "R5 Operating System" small above it (as "Install R5 Operating System" in the installer) |
| W6 | Chosen in advance | Try R5, as today; Enter never starts the installer by itself |
| W7 | Finding the language | The pill's language item, and one small line under the cards: "Change the language and keyboard at the top right." |
| W8 | Under the card titles | Nothing: a title and an icon only |
| W9 | Card icons | Real Haiku icons. Try R5: the plain hard disk without a logo, `kDriveIcon` of Haiku's disk drivers (`haiku/src/add-ons/kernel/drivers/disk/scsi/scsi_disk/scsi_disk.cpp`; the same picture in `nvme_disk` and `virtio_block`). Install R5: the Installer's application icon (`haiku/src/apps/installer/Installer.rdef`), byte for byte the same as FirstBootPrompt's own `'VICN'` resource "Installer" |

### Texts

| Where | Text |
|---|---|
| Line above the title | "R5 Operating System" |
| Title | "Try or install R5" |
| Cards | "Try R5" · "Install R5" |
| Under the cards | "Change the language and keyboard at the top right." |
| Button | "Next" (T6) |
| Pebble menu | "Terminal" · "DriveSetup" |

The texts are English and translated through FirstBootPrompt's catalog, as today.

### What it does

- **Next** with Try R5 does what "Try R5" does today: `BLaunchRoster().Target("login")` (`BootPrompt.cpp`). With Install R5: `BLaunchRoster().Target("installer")`, and the installer's backdrop and panel take the same place, so the user sees the panel change, not a window close and another open. How the two programs hand over without showing the bare desktop is decided in the code round.
- **Language list** (`w1l`): the languages that have a FirstBootPrompt catalog, each in its own name (`_PopulateLanguages()`). A choice changes the texts at once and picks the keyboard for that language (`_KeymapItemForLanguage()`), as today. The keyboard item opens today's keymap list.
- **No step line and no Cancel.** The step line starts at the installer's first screen. Restart and shut down are the pill's power item; today's question when the window is closed ("Quit R5" … "Restart system") goes with the window frame, which the full screen has no more.
- **Safe mode:** the plain light panel, as the installer (G1); the pill without glass.

### Inventory

| Piece | Existing class or call | Missing |
|---|---|---|
| Full screen with the wallpaper, glass or plain panel | The installer's backdrop and panel (step 2 of section 6), `set_window_glass()`, `set_window_shadow()` | Nothing once installer step 2 is in |
| Header (pebble, small line, title) | `BIconView` with `r5_pebble_bitmap()` (`R5Pebble.h`), two `BStringView`s, as in the installer | Nothing |
| Two cards and Next | `BChoiceCard` (installer step 1), `BAccentButton` | `BChoiceCard::SetIconAbove()` (libr5ui, added 7 Dec 2026): the card could only draw a marker or a small icon at the left |
| Card icons (W9) | Install R5: FirstBootPrompt's own `'VICN'` resource "Installer", already on today's button. Try R5: the bytes of `kDriveIcon` from the disk drivers | The hard disk bytes are copied unmodified into FirstBootPrompt's resources as a new `'VICN'` (MIT, like the driver). The "Desktop" resource is then no longer used |
| Language and keyboard | `MutableLocaleRoster::SetPreferredLanguages()`, `Keymap::Load/Save/Use()`, the code already in `BootPromptWindow.cpp` | They move from the panel into the pill's language and keyboard items |
| Pill, pebble menu | Deskbar's installer mode (answer 25) | The welcome item set: FirstBootPrompt starts Deskbar with `--installer --welcome`; a running pill switches sets through `B_ARGV_RECEIVED` |
| Restart, shut down | The power item (section 5) | New with the pill |

Decided by the lead (7 Dec 2026, owner away): the installer's views are shared as private source (FirstBootPrompt compiles `InstallViews.cpp`), not as a library class; the welcome screen stays until the installer's window is on screen (`R5_INSTALLER_SHOWN`), and quits after 10 seconds without it, logged; one pill runs from the welcome screen into the installer and switches its items, and Try R5 quits it before the sign in so there are never two Deskbars. The unused "Desktop" icon is removed; the look of the live stick is not changed here. Both panels have the yellow tab "R5 Operating System" without buttons (owner, 7 Dec 2026), and the panel with its tab is centred the same way in both programs.

Order: the code for this screen comes after #5000 is merged, the owner says go, and with or after installer step 2 (the pill). Before the pill exists, language and keyboard have no place on this screen, so the welcome screen cannot change earlier.

## 2. Decided (owner, 7 Dec 2026)

| # | Topic | Choice |
|---|---|---|
| 2 | First version | Erase a disk first. Next to Windows and the boot menu come in the next round |
| 3 | Layout | A window with **Next**, one question per screen; the last screen lists all choices (a change from 23 Nov's one page, chosen again on 7 Dec) |
| 4 | Program | The same Installer program and signature, a new window; `WorkerThread` and the copy engine stay |
| 5 | Disk | A card per disk: name, size, what is on it, how full; one disk is chosen already; never the stick R5 runs from |
| 6 | Optional packages | Removed; everything on the stick is installed |
| 7, 11, 12 | Account | A step in the installer, before the overview: name, login name (suggested, editable), password with the show button and the strength bar |
| 8, 9 | Look | Full screen: the R5 wallpaper with a large glass panel in the middle; the plain panel only in Safe mode (G1) |
| 10, 13, 14 | Pill | The Deskbar pill (the Compact layout), top right, floating, with language, keyboard, Wi-Fi, battery, clock and power |
| 15, 17 | Pebble menu | The wave pebble with three items: Try R5, Terminal, DriveSetup; gray while the disk is written; Try R5 asks first |
| 16 | Failure | What went wrong in plain words and whether files are safe, **Try again**, **Save the log to the USB stick** |
| 18 | Next to Windows in version 1 | Shown gray, "Coming soon". Since 14 Dec 2026 it works in free space the person made in Windows (section 18) |
| R2.1 | While installing | The window turns into the progress |
| R2.2, 19 | Before erasing | The backup tick, then an alert that names the disk; Cancel is the default button, **Erase and install** is red |
| R2.3, 21 | Start after installing | A firmware boot entry "R5 Operating System" first in the boot order, the fallback `EFI/BOOT/BOOTX64.EFI`, and `BootNext` set to the installed R5 |
| R2.4 | Carry over | Language, keyboard and Wi-Fi with its password, in version 1 |
| 20 | Done | Restarts by itself after 10 seconds, also with the stick still in; Restart now restarts at once (owner, 8 Dec 2026) |
| 22 | Boot menu, R5 alone | Not shown; hold Space or Esc. With Windows on the disk it shows for 5 seconds (23 Nov); since 14 Dec 2026 for 10 seconds, then Windows (section 18) |
| 23 | Between screens | A short slide (about 0.25 s) with the GPU and Animations on; instant without |
| 24 | Choose a partition myself | A card per partition, **Change partitions…** opens DriveSetup, the cards are read again when it quits |

Still from 23 Nov: R5 suggests 64 GB next to Windows; Windows keeps what it uses plus 20 GB; R5 gets at least 20 GB; with BitLocker on R5 never writes to the disk and explains Disk Management.

## 3. Inventory: each piece and what it uses

Order of looking: R5 libraries, then Haiku kits and apps, then new. "New" is only written where nothing was found.

| Piece | Existing class or call | Where | Status |
|---|---|---|---|
| Full-screen backdrop with the wallpaper | `BWindow` (`B_NO_BORDER_WINDOW_LOOK`, frame of `BScreen`), `BTranslationUtils::GetBitmap()` of the default wallpaper | Haiku Interface and Translation Kits | Exists. Which file is the default wallpaper: to read from the Wallpaper page before building |
| Installer panel, square and glass (section 12) | `BWindow` with `set_window_glass()`, `set_window_shadow(B_WINDOW_SHADOW_FULL)`; `set_window_corner_radius()` stays 0 | `libr5ui`, `<WindowEffects.h>` (`docs/LIBR5.md`, Window effects) | Exists. Glass blurs the backdrop window below; in the CPU mode it is the plain theme panel |
| Slide between screens | `BCardLayout` for the screens; the slide only with `window_effects() & B_WINDOW_ANIMATIONS` and `window_effects_active()` | Haiku Interface Kit; `libr5ui` | The slide inside one window: **not found** as a shared call (`set_window_transition()` moves a whole window). Decide in step 2 whether a short in-window slide is drawn by the installer or left out |
| Header (pebble, title, subtitle) | `BIconView` (pebble, 44 px, margin cropped) and two `BStringView`s; or `BPageHeader` | `libr5ui` | Exists. `BPageHeader` puts the icon at the right (Settings); the installer has it at the left as on 23 Nov, so `BIconView` + string views |
| Step line (1 How › 2 Disk › …) | `BStringView`s | Haiku | Exists |
| Choice cards (How) and disk/partition cards | `BActionCard` (title, summary, tags, `SetHighlighted()`), `BInvoker` | `libr5ui`, `<ActionCard.h>` | Exists. Whether `SetHighlighted()` looks like a selected card, and a gray (disabled) card for "Coming soon": to check in `ActionCard.cpp`; if missing, added at the end through the reserved slots |
| "Coming soon" | `BActionCard::AddTag()` | `libr5ui` | Exists |
| Disk list | `BDiskDeviceRoster`, `BDiskDeviceVisitor`, `BPartition` (size, content type, name, `IsReadOnly()`), the source/target visitors in `WorkerThread.cpp` | Haiku Storage Kit; Installer | Exists |
| "What is on it" (Windows, files) | `BPartition::ContentType()` / `ContentName()`; NTFS with `Windows` folders seen through the mounted volume | Haiku Storage Kit | Partly: the words come from the content type; "Windows is on it" needs one check, written in step 1 |
| Never the stick | the boot volume (`BVolumeRoster::GetBootVolume()`) and its device, as `TargetVisitor` already skips it | Haiku; `WorkerThread.cpp` | Exists |
| Erase: GPT, EFI partition, BFS | `BPartition::PrepareModifications()`, `Initialize("gpt")`, `CreateChild()` (EFI type, FAT32 `Initialize`), `CreateChild()` (BFS), `CommitModifications()`, `Unmount()` | Haiku Storage Kit; air/OS's whole-disk mode as reference (`docs/design/INSTALL-UPDATE.md`, `WorkerThread.cpp:970` there) | Exists in the kit. The code in the Installer is new |
| Change partitions… | DriveSetup, launched and watched as today (`_LaunchDriveSetup()`) | Installer | Exists |
| Account fields | `BTextField`, `BPasswordControl`, `BPasswordStrengthBar` (`StrengthOf()`, `HintFor()`) | `libr5ui` | Exists (Sign in's first-start screen uses them) |
| Making the account on the target | `set_first_password()`, `make_password_hash()` in AccountAdmin | `distro/users/AccountAdmin.h:98-107` | **Works on the running system, not on another volume.** A call that writes `passwd`, `group`, `shadow` and the home on the target is new (section 5) |
| Overview list with Change | `BStringView`s in a `BGridLayout`, a link-style `BButton` per row | Haiku | Exists |
| Backup tick | `BCheckBox` | Haiku | Exists |
| Install button, red Erase button | `BAccentButton` (Install); a red button: **not found** | `libr5ui` | Red: new or a colour on `BAccentButton`. To decide in step 1 (one new call at the end of `BAccentButton`, or `SetViewColor` of a plain `BButton` with the control look) |
| Erase alert | `BAlert` with `B_STOP_ALERT`, Cancel as default (`SetShortcut`, `B_CLOSE_ON_ESCAPE`) | Haiku | Exists, except the red button above |
| Progress | `BStatusBar`; `ProgressReporter` (bytes, items, time left) | Haiku; Installer | Exists |
| Step list during install | `BStringView` + `r5_icon_bitmap()` for done/now/waiting | `libr5icons` | Exists |
| Failure screen | `BNote` (red tint) | `libr5ui` | Exists |
| Save the log to the stick | `BFile` copy of the installer log to the stick's volume (the boot volume) | Haiku | Exists. The installer does not keep a log file today (`printf`/`ERR` only): writing one is new |
| Carry language | `BLocaleRoster` writes `Locale settings` (`haiku/src/kits/locale/LocaleRosterData.cpp:452`) | Haiku Locale Kit | Exists; the installer copies that file to the target's user settings |
| Carry keyboard | `Key_map` in the user settings (`haiku/src/preferences/keymap/Keymap.cpp:350`) | Haiku | Exists; copy the file |
| Carry Wi-Fi | `BNetworkRoster::AddPersistentNetwork()` (`distro/network/netapi/NetworkRoster.cpp:233`) writes through net_server | `distro/network` | Exists for the running system; for the target, copy net_server's settings file. Which file and where the password is stored: to read before building |
| Pill | Deskbar's Compact layout, `R5Deskbar::kLayoutCompact` | `distro/desktop/src/apps/deskbar/DeskbarStyle.h:57`, `DeskbarStyleViews.cpp` | Exists, inside Deskbar (app-private) |
| Pill menu place | `TDeskbarMenu::_ModernLocation()`: beside the pebble, on the side facing the screen, tops level, 8 apart | `DeskbarStyleViews.cpp:1325` | Exists |
| Wi-Fi, battery, clock in the pill | Tray replicants `NetworkStatusView`, `PowerStatusView`, the clock in `StatusView` | `distro/rest/src/apps/networkstatus`, `distro/desktop/src/apps/powerstatus`, `distro/desktop/src/apps/deskbar/StatusView.cpp` | Exist |
| Keyboard in the pill | `input_server` has a Deskbar replicant (`distro/rest/src/servers/input/InputServer.cpp`) | `distro/rest` | Exists; whether it shows the keymap or only input methods: to read before building |
| Language in the pill | **Not found** as a tray item | — | New |
| Power in the pill | **Not found** as a tray item; shutdown and restart are in the Deskbar menu | — | New. The Restart and Shut down buttons of Sign in (`distro/login/LoginView.cpp`, `docs/design/FAST-USER-SWITCHING.md`) are the existing model for its two choices |
| Restart after 10 s | `BMessageRunner`; the restart as FirstBootPrompt does it on the live stick (`_kern_shutdown(true)`, `distro/rest/src/apps/firstbootprompt/BootPrompt.cpp:90`) | Haiku; `distro/rest` | Exists |
| Stick removed | `BDiskDeviceRoster::StartWatching()` (`B_DEVICE_REQUEST_DEVICE_LIST`) | Haiku Storage Kit | Exists |
| Fallback loader | `WorkerThread::InstallEFILoader()` | Installer | Exists; called automatically instead of from Tools |
| Firmware boot entry, BootOrder, BootNext | R5 EFI runtime module: only `get_variable()`; "no userland interface and no `SetVariable` yet" | `docs/EFI-RUNTIME.md:14`, `distro/kernel/src/add-ons/kernel/generic/efi/efi.cpp` | **Missing.** Kernel work (section 5). Step 3 (7 Dec 2026): `set_variable()`, `/dev/misc/efi_vars`, sudo_server and `r5_efi_add_boot_entry()` / `r5_efi_set_boot_next()` in `libr5admin` (`docs/LIBR5.md`, "Firmware boot entry"); the installer's calls come in its own change |
| Boot menu in the loader | Haiku's loader menu (`haiku/src/system/boot/loader/menu.cpp`), Space at start | Haiku boot loader | Exists for R5 states and Safe mode. Starting Windows: the EFI loader calls no `LoadImage`/`StartImage` (search of `haiku/src/system/boot/platform/efi`: no hits). New in the round after |
| BitLocker, hibernation (round 2) | `libntfs` in R5 has `ntfs_hiberfile_open()` (`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/volume.c:743`) | `distro/rest` | Hibernation: exists in the library. BitLocker: not found; a new check of the volume's boot sector |
| Shrinking NTFS (round 2) | `ntfsresize` (ntfs-3g, GPL-2.0-or-later) as a separate program | `docs/design/INSTALL-UPDATE.md`, licence check | Not in the tree; owner's go still needed |

## 4. Per screen: what changes

All screens draw with `BControlLook` and `ui_color()`, so the R5, Classic and dark themes work. Text on the glass is drawn with `B_OP_ALPHA` (`docs/LIBR5.md`, Window effects).

| Screen | Today | New |
|---|---|---|
| Frame | One Haiku window with a yellow tab | Full screen: backdrop with the wallpaper, the round glass panel (800 × 580 at font 12, scaled with the font), the pill top right. The panel has the yellow tab of the R5 decorator with "R5 Operating System" and no buttons, and cannot be moved (owner, 7 Dec 2026); the welcome screen's panel is the same window shape |
| 1 How | (none: source/target menus) | Three cards: Next to Windows (gray, "Coming soon"), Erase a disk (chosen), Choose a partition myself. Chips with what comes along. Cancel, Next |
| 2 Disk | "Onto:" pop-up menu | Cards per disk with a fill bar; a note that names what will be erased and that nothing changes before Install. In "myself": cards per partition and Change partitions… |
| 3 Account | (none: Sign in's first start) | Name, login name, password, repeat; strength bar; "This account is the administrator" |
| 4 Overview | Begin | Every choice with Change; the backup tick; Install (accent) gray until ticked; Cancel the default button. Install opens the erase alert |
| Installing | Progress bar under the menus | The same panel: the six steps (Prepare the disk, Copy, Set up recovery, Create your account, Bring along your settings, Add R5 to the start list; the line above the bar names the step, such as "Copying files" and "Setting up recovery", owner 8 Dec 2026), the bar, time left, "keep the power cable in"; Stop asks first |
| Failed | A `BAlert` with the error | What happened, whether files are safe, Try again, Save the log to the USB stick, Restart |
| Done | Status text + Quit/Restart | "R5 is installed", "Your computer restarts in 10 seconds." counting down each second, restart at 0, Restart now restarts at once; without a start-menu entry (or when `BootNext` failed) one more line: "If R5 doesn't start, choose the disk in your computer's start menu." Nothing waits for the stick to be taken out (owner, 8 Dec 2026) |
| Tools menu | BootManager, boot sector, EFI loader | Gone from the window. The EFI loader is written by itself; BIOS still runs `makebootable` |
| Pebble menu | — | Try R5, Terminal, DriveSetup |

## 5. New code and where it goes

| What | Where | Licence | Notes |
|---|---|---|---|
| New Installer window: the backdrop, the panel, one view per screen, the alert, done and failed | `distro/rest/src/apps/installer/` (the R5 copy): new `InstallerBackdrop`, `InstallerPanel`, `HowView`, `DiskView` (name to avoid DriveSetup's: `TargetCardsView`), `AccountView`, `OverviewView`, `ProgressView` | Original Haiku files keep MIT and their copyright; R5 parts in SPDX snippets; new files MIT "R5 Operating System Contributors" | `InstallerWindow` is replaced by these; `WorkerThread`, `CopyEngine`, `UnzipEngine`, `ProgressReporter` stay |
| Erase a disk | `r5_prepare_whole_disk()` in the same copy | as above | GPT, EFI (FAT32, 300 MiB since 23 Dec 2026, so that it also fits disks with 4096-byte sectors), BFS for the rest; refuses the boot device, read-only and too small disks, and disks whose sectors are not 512 or 4096 bytes, and disks with sectors of 4096 bytes when the computer started through BIOS |
| Fallback loader automatically | `WorkerThread` | as above | Calls `InstallEFILoader()` on the new EFI partition, without the rename question on a fresh disk |
| Installer log | `WorkerThread` | as above | One text file in the system log folder (`B_SYSTEM_LOG_DIRECTORY`, only root writes there) of the live system, opened without following a link (another account: its own file in the temporary folder); "Save the log" copies it to the stick. Never passwords (AGENTS.md) |
| Account on the target volume | `distro/users/AccountAdmin` (new call at the end), carried out by `sudo_server` through `r5_admin_send()` like `kMsgSudoFinishInstall` | MIT | Writes `passwd`, `group`, `shadow` (Argon2id through `make_password_hash()`) and the home under the target, with the uid rule of `docs/MULTIUSER.md`. The password is passed in a `BMessage`, never in argv or a log |
| Settings carried over | `r5_carry_settings()` | MIT snippet | Copies `Locale settings`, `Key_map` and the net_server settings to the target account's home. The account must exist first, so this runs after the account step of the progress |
| Pill in installer mode | Deskbar (`distro/desktop/src/apps/deskbar`) | MIT snippets | The real Deskbar in Compact layout with an installer mode: no application icons, no chevron, the three-item menu (answer 25) |
| Language and power tray items | Deskbar replicants in `distro/desktop` | MIT | Language opens a small list (the Locale Kit), power opens the restart/shut down choice |
| EFI `set_variable()` and boot entries | `distro/kernel/src/add-ons/kernel/generic/efi/` (at the end of `efi_module_info`, as `docs/EFI-RUNTIME.md:14` already says), a userland path only through the admin path | MIT | Kernel and firmware: a test on QEMU with OVMF first, then one hardware boot. Never Secure Boot variables |
| `r5_efi_add_boot_entry()`, `r5_efi_set_boot_next()` | A shared library: **`libr5admin`** is the place for calls a service carries out because of who asked; the calls go at the end of `<R5Admin.h>` and into `docs/LIBR5.md` | MIT | C functions with the `r5_` prefix (quiet system calls, AGENTS.md API style) |
| Red button | `libr5ui`: a call at the end of `BAccentButton` (for example `SetDestructive(bool)`) | MIT | Described in `docs/LIBR5.md` and `docs/APPEARANCE-KIT.md` in the same change |
| Selected and gray `BActionCard` | `libr5ui`, at the end, only if `SetHighlighted()` is not enough | MIT | Check first |

Nothing goes into `libbe`.

## 6. Order of the steps (one PR each, the lead builds)

1. **Installer window, erase a disk.** The new screens (How, Disk, Account, Overview, Installing, Failed, Done) in a normal window first, the erase path, the fallback loader written by itself, the account on the target, the settings carried over, the log. Test: QEMU with an empty second disk; then a disk with an NTFS partition to see the warning names it.
2. **Full screen and the pill.** The backdrop and the glass panel; Deskbar's installer mode (or the libr5ui class, after question 25); the language and power items. Test: QEMU with Lavapipe (glass) and in Safe mode (plain panel).
3. **Firmware boot entry and BootNext.** `set_variable()` in the EFI module, the admin path, the two `r5_` calls, and the installer uses them. Test: QEMU with OVMF (the entry shows in the firmware's boot menu, BootNext starts the disk with the stick still in); then one boot On Selected Hardware. The calls came with #5019; the installer uses them since 8 Dec 2026: as the very last step of stage 5, after the fallback loader and after the finish script succeeded, `r5_add_boot_entry()` adds the entry, sets `BootNext` and logs one line, so a failed install never touches the firmware's variables. Not fatal: on any error, `B_NOT_SUPPORTED` included (a BIOS start, Safe mode), the install still counts as done and the fallback loader starts R5. The result goes to the window in `MSG_INSTALL_FINISHED`: int32 `"boot entry"` (the status) and int32 `"boot entry number"` (the entry's number once it was added, also when `BootNext` failed after it; -1 when none), so Done can tell "R5 is first but BootNext failed" from "no entry". Since the owner's words of 8 Dec 2026 Done uses it: any result but `B_OK` adds the start-menu sentence under the 10-second countdown (answer 27).
4. **Next to Windows** (round 2): the checks (BitLocker, Fast Startup and hibernation, enough room, disk healthy), ntfsresize after the owner's go, the share bar, 64 GB.
5. **Boot menu** (round 2): starting Windows from the R5 loader (`LoadImage`/`StartImage`), the 5-second menu with Windows, Space/Esc with R5 alone.

## 7. Risks, as design steps

| Risk | Design step |
|---|---|
| Erasing the wrong disk | The stick is never listed; one disk is preselected only when it is the only one; the disk is named on the Disk screen, in the overview and in the alert; the backup tick; Cancel is the default; nothing is written before the alert's red button |
| Data loss during the erase | Nothing to save after the alert: the user agreed to erase. The failure screen says honestly that the disk is already erased and the stick is unchanged |
| A half-written disk that does not start | The loader and the boot entry are written last, after the copy succeeded; a failed copy leaves no boot entry, so the computer does not try to start a broken R5 |
| Firmware boot variables | Only `Boot####`, `BootOrder` and `BootNext` of the global GUID; never Secure Boot variables (`docs/EFI-RUNTIME.md`); the entry is added, Windows' entry is kept; if writing fails, the fallback file still starts R5 on most computers and the Done screen says to choose the disk in the computer's start menu |
| Windows resets the boot order | Answer R2.3: the fallback file stays. R5 can check its own entry at each start and put it back (later, with the boot menu round) |
| BitLocker (round 2) | Read the boot sector of every NTFS partition; with BitLocker R5 never opens it for writing and shows the Disk Management steps |
| The NTFS partition is mounted while it gets smaller (round 2) | The installer holds the partition from before the minimum size is read until `ntfsresize` has ended (`R5_DEVFS_HOLD_PARTITION`, 31 Dec 2026). The kernel then refuses mounts and changes of it, and changes of the partition table around it, so its name in `/dev/disk` stays. When the installer is stopped halfway, `ntfsresize` still finishes, and the hold ends with it. A shutdown waits until the write has ended. After a write that failed the partition stays held until the installer ends (`kInstallNtfsWriteFailed`). A disk whose medium can be taken out is refused |
| Hibernated Windows or Fast Startup (round 2) | `libntfs` already detects a hibernated volume; the check screen explains Shift + Shut down |
| ntfsresize licence (round 2) | GPL-2.0-or-later, as a separate program started by the installer; source, `LICENSES/GPL-2.0`, `THIRD_PARTY_NOTICES.md` and `docs/LICENSING.md` in the same PR; never pasted into MIT code. Owner's go first. The existing gap: R5's NTFS driver (also ntfs-3g, GPL-2.0-or-later) is not in the notices yet |
| Password in the clear | The account password goes only in a `BMessage` to `sudo_server` and is hashed there; the Wi-Fi password goes to the key store, which is encrypted since 24 Nov 2026 (`distro/keystore`), and the overview does not show it |
| Restart while the stick is in | `BootNext` (step 3). Since 8 Dec 2026 the installer sets `BootNext`, so a restart with the stick still in starts the new disk on a UEFI computer; Done counts down 10 seconds and restarts, without waiting for the stick (answer 27) |

## 8. Decided after the design (owner, 7 Dec 2026)

| # | Topic | Choice |
|---|---|---|
| 25 | Pill | The real Deskbar in the Compact layout with an installer mode: no application icons, no chevron, the three-item menu |
| 26 | Language and power tray items | For now only in the installer. For the normal Deskbar: [#4987](https://github.com/r5-operating-system/r5os/issues/4987) (language), [#4988](https://github.com/r5-operating-system/r5os/issues/4988) (restart and shut down) |
| 27 | Done | Changed 8 Dec 2026 (owner): the installed system starts also with the stick still in (`BootNext`, and the EFI loader that boots its own disk), so Done no longer waits for the stick. Title "R5 is installed", text "Your computer restarts in 10 seconds." counting down each second, restart at 0; Restart now restarts at once. When the start-menu entry failed (`"boot entry"` in `MSG_INSTALL_FINISHED` is not `B_OK`, `BootNext` failing included) a line is added: "If R5 doesn't start, choose the disk in your computer's start menu." Before 8 Dec: Done waited for the stick to be taken out |
| 28 | Updates while installing | Later, not in this design: [#4991](https://github.com/r5-operating-system/r5os/issues/4991). R5 has no online package server yet. Once it does, first the installed system looks for updates on its first start through Software update; an installer option "Download updates while installing" may follow, using the same package code |

Glass without a GPU (G1, owner, 7 Dec 2026): the installer always uses glass where the compositor runs. Without a usable GPU, Lavapipe composes (`docs/APP-SERVER-COMPOSITOR.md`, "At session start") and Skia raster draws the windows (#4939, #4981); `window_effects_active()` is true, so the glass blur runs on the CPU through Lavapipe. Shadow and Frosted glass are on by default (Balanced). The plain panel is only for Safe mode (the CPU mode, no compositor) and for a start where Lavapipe cannot create its device. How much CPU the blur takes while files are copied is not measured; step 2 records it in QEMU. The installer only: the system's own default theme stays as it is (G2).

## 9. Still to read before step 1

- The default wallpaper file (from the Wallpaper page).
- What `BActionCard::SetHighlighted()` draws, and whether a gray card is possible.
- What the `input_server` replicant shows (keymap or only input methods).
- net_server's settings file for Wi-Fi and where it keeps the password.
- The slide between screens (answer 23) has no shared call for a view inside one window; decide in step 2.

## 10. Texts (owner, 7 Dec 2026)

Chosen after a look at the installers of Windows, macOS, FreeBSD, OpenBSD, Fedora, Ubuntu and elementary OS (titles as questions, nouns or instructions; the consequence in the erase choice; no technical names such as Ubuntu's "Windows Boot Manager"; "(Advanced)" for the expert path). The texts are English and translated through the catalogs.

| # | Topic | Choice |
|---|---|---|
| T1 | Screen titles | Instructions (as macOS and Windows 24H2) |
| T2 | Erase choice | "Erase disk and install R5" |
| T3 | Expert choice | "Choose a partition myself (advanced)" |
| T4 | Windows choice | "Install next to Windows" |
| T5 | The titles | "Choose how to install" · "Choose a disk" · "Create your account" · "Check and install" |
| T6 | Forward button | "Next" |
| T7 | Full product name | Window title ("Install R5 Operating System"), installing ("Installing R5 Operating System") and done ("R5 Operating System is installed"); "R5" everywhere else |
| T8 | Case | Sentence case: only the first letter |
| T9 | Erase alert | A consent as Windows does: a tick "I understand that everything on Internal disk will be erased."; the red "Erase and install" works only when ticked |
| T10 | Backup tick | "I have a backup of my files" |
| T11 | Done | "R5 is installed" |
| T12 | Failure tone | Calm and honest: "R5 couldn't be installed", what happened in one sentence, what it means for the disk and the stick, what to do; the technical line small below |
| T13 | Where the ticks go | Backup tick on "Check and install"; the consent tick in the alert after Install |
| T14 | Account fields | "Your name" · "Username" · "Password" · "Confirm password" |
| T15 | While installing | No step list: only the bar with the time left (as macOS); replaces the five step lines |
| T16 | "What comes along" row on screen 1 | Left out; it is in the overview |

Where this changes section 4: the progress shows only the bar and the time left (T15), and screen 1 has no "comes along" row (T16).

## 11. The installing screen (owner, 7 Dec 2026)

- The bar and the time left move to the bottom, above the "keep the power cable in" note.
- The wave pebble stands large in the middle and pulses as the start splash does: from fully visible to 55 % and back, a cosine of 1.6 s, without scaling (`distro/app_server/CompositorAnimations.cpp:31-34`, `_SplashLayers()`; the splash layer keeps `animScale` 1.0). Only while the compositor runs (`window_effects_active()`, on RADV or Lavapipe) and `B_WINDOW_ANIMATIONS` is on; in Safe mode it stands still.
- How: the splash pulse lives in the compositor and is not a call a program can use. The installer draws the pebble itself (`BIconView`'s bitmap with `B_OP_ALPHA` and a constant alpha) and steps the alpha with a `BMessageRunner`. The same numbers are used; if a second program wants a pulse, it becomes a shared call in `libr5ui` then, not now.
- Other animations may come later; this one first.

## 12. Look: square and light (owner, 7 Dec 2026)

- **Square:** the panel, the cards, the buttons, the alert and the pill (Deskbar's "rounded" off). Round corners may come later as a choice somewhere; until then square.
- **Light:** the colours of the Deskbar and of the light theme (owner, correcting a first square mockup in `#d8d8d8`). Deskbar draws its own surface: glass `rgb(240,245,252)`, without effects (Safe mode) `#eef1f5` against an edge and `#eef2f8` floating (`distro/desktop/src/apps/deskbar/DeskbarStyle.cpp`, `SurfaceColor()`). R5 Modern light: panel `#eef1f5`, fields and lists `#ffffff`, controls `#f7f8fa` with `#b4bcc8` (`docs/design/THEMING.md`, A1).
- Glass stays: the panel is glass in the GPU mode and the plain light panel without it.
- **Decided (owner, 7 Dec 2026):** the default theme R5 is already square and light. Its windows (`R5Decorator`) and controls (`R5ControlLook`) are square, and it gets the same light colours as R5 Modern: `modern_controls()` in `distro/ui/Themes.cpp` is true for both control looks, so both get `kModernLightColors`, and both decorators take their colours from `ui_color()`. The installer draws only with `BControlLook` and `ui_color()`; no new theme and no colours of its own. An earlier version of this section said the R5 theme had Haiku's grey factory colours; that was wrong. The mockup keeps an "R5 Modern (round)" button to compare.

## 13. Descriptions and small texts (owner, 7 Dec 2026)

Chosen after a second look at what the other installers write under their choices (one short, impersonal sentence that starts with what happens and names the consequence; Fedora, Ubuntu).

| # | Where | Text |
|---|---|---|
| P1 | Under "Erase disk and install R5" | "Deletes all files on the selected disk, such as documents, photos and other operating systems." |
| P2 | Under "Choose a partition myself (advanced)" | "Choose an existing partition, or create or resize partitions yourself in DriveSetup." |
| P3 | Under "Install next to Windows" | "Keeps Windows and its files, and makes room for R5. Choose which one to start each time the computer starts." |
| P4 | Tag on the gray choice | "Not available yet" (replaces "Coming soon", answer 18) |
| P5 | Under the disk cards | "The installation media is not shown." |
| P6 | Warning at the bottom of "Choose a disk" | Left out |
| P7 | Disk card | "512 GB · Windows"; "Empty" when nothing is on it |
| P8 | Beside "Change partitions…" | "Opens DriveSetup." |
| P9 | Partition cards | Plain words: "Windows · 411 GB", "Free space · 64 GB", "Start files · 260 MB", "Windows recovery · 1 GB" |
| P10 | Hint beside Username | Left out |
| P11 | Under the account fields | "This account is an administrator. You can add more accounts later in Settings." |
| P12 | Under the backup tick | Left out |
| P13 | "Start" row in the overview | Left out |
| P14 | Row with language, keyboard and Wi-Fi | "Settings" |
| P15 | While installing | Only the pulsing pebble and the bar with the time left; no subtitle, no note |
| P16 | Text in the erase alert | "All files on Internal disk (512 GB), such as documents, photos and Windows, will be deleted. This cannot be undone." |
| P17 | Failure | "An error occurred while copying files to Internal disk. You can try again, or save the log for a bug report." The technical line small below |
| P18 | Done | "Your computer restarts in 10 seconds." (counts down); without a start-menu entry also "If R5 doesn't start, choose the disk in your computer's start menu." |
| P19 | Failure button | "Save log": on the USB drive that is connected, or on one chosen from a menu when there are more (since 23 Dec 2026); without one, on the Desktop of the installation media |
| P20 | First item of the pebble menu | "Try R5 without installing" |
| P21 | Disk row in the overview | "Internal disk · 512 GB · Windows", the same as the disk card (no "Windows will be erased": the choice and the alert say it) |
| P22 | "How" card with more than one other system | One card with every name: "Install next to Windows and Ubuntu"; the line under it "Keeps Windows, Ubuntu and their files, and makes room for R5." With three or more: "Install next to the other operating systems", the names in the line under it. Names as in B8. Ubuntu's own wording for this case was not found in a source |
| P23 | Whose room R5 takes, with two or more systems | Chosen on the disk screen: a card per system with its free space. Free space without a system comes first; otherwise the one with the most free space is chosen in advance, with the share bar (64 GB) under it |

The password hint comes from `BPasswordStrengthBar::HintFor()` (`distro/ui/PasswordControl.cpp:644-650`), not from the installer.

## 14. Boot menu texts (owner, 7 Dec 2026)

Haiku's own loader says "Welcome to the / Haiku Boot Loader" with a copyright line (`haiku/src/system/boot/platform/generic/text_menu.cpp:226-233`); GRUB and Windows Boot Manager choose with the arrow keys and count down (their exact lines were not confirmed in a source).

| # | Where | Text |
|---|---|---|
| B1 | Top | "Choose an operating system" (no product name, no copyright line) |
| B2 | Help line | "Use the arrow keys to choose, then press Enter." |
| B3 | Countdown (another system on the disk) | "<default> starts in 10 seconds" (5 until 14 Dec 2026), with the name of the default system (B7); the wait comes from `R5BootMenu` (section 18) |
| B4 | Main menu | Three lines: "R5 Operating System", one line per other system found (B8), in their place "Windows" in the mockup, "Advanced options…". Haiku today has two separate submenus, "Select boot volume/state" and "Select safe mode options" (`haiku/src/system/boot/loader/menu.cpp:1630-1634`); R5 puts them under one entry, as Ubuntu's GRUB puts older versions and recovery mode under "Advanced options" |
| B5 | Advanced options | "R5 Operating System, previous state…", "Safe mode", "Safe mode options…", "Debug options…", "Back". Safe mode starts at once; the options submenu keeps Haiku's safe mode and debug items |
| B6 | Choosing the default | Its own step after Disk, only when R5 is installed next to another system: one card per system found, R5 included; you pick which starts by default. Title: "Choose a default operating system", as on the page of the same name in Windows' boot menu |
| B7 | Chosen in advance | The system that started until now stays the default; R5 is chosen in the menu |
| B8 | Names | From the firmware's `Boot####` entry ("Windows Boot Manager", "ubuntu"), with a tidy form for known names: "Windows", "Ubuntu". Unknown names are shown as they are. The same name is used in "Install next to …" (T4, P3) |
| B9 | Changing it later | In Settings, under System, behind the lock: [#4992](https://github.com/r5-operating-system/r5os/issues/4992) |

Not only Windows (owner, 7 Dec 2026): the boot menu and the default work for every system with a UEFI loader (Windows, Ubuntu, …). Starting one needs the same new loader code as Windows (`LoadImage`/`StartImage`, step 5). Installing next to Ubuntu needs ext4 shrinking, a different tool from NTFS shrinking; like next to Windows it stays gray in the first version.

## 15. Answers while building step 1 (owner, 7 Dec 2026)

| Topic | Choice |
|---|---|
| Choice cards | A new shared class `BAppearanceKit::BChoiceCard` in libr5ui, shaped like `BRadioButton` (one chosen per parent, `SetEnabled()`), with the radio dot and border of the mockup. The Theme and Wallpaper pages move to it later in their own change ([#4995](https://github.com/r5-operating-system/r5os/issues/4995), [#4996](https://github.com/r5-operating-system/r5os/issues/4996)) |
| Icons | Real Haiku icons: a disk card shows the icon of the device (`BPartition::GetIcon()`); the done screen shows Haiku's `dialog-information`; the erase alert and the failure note show `dialog-error` (the mockup's own drawings were placeholders) |
| Red button and red note | `BAccentButton::SetDestructive()` and `BNote::SetKind(B_NOTE_ERROR)`, both added at the end (section 5) |
| Account | The `user` account on the target is renamed to the chosen username, and its home `/boot/home/users/user` to `/boot/home/users/<username>` (`rename_image_home()` in `sudo_server`, since the home layout of 9 Dec 2026; before, the home stayed `/boot/home`); the real name and the Argon2id password are written by `sudo_server` (`kMsgSudoInstallAccount`), never in argv or the log |
| EULA | Stays before screen 1. The mockup gets an EULA screen first, with the owner's yes, before it is changed in the code |
| Started from Try R5 | Not a route to install (owner, 7 Dec 2026, replaces the first answer that Try R5 opens the screens in a normal window). The installer runs as root from the welcome screen only (see the next row; the welcome screen itself is section 1a). Try R5 has no Installer in the Deskbar and no desktop icon. When the program is still started there another way (Terminal, a double-click in `/system/apps`), "Before you install" shows a red note ("For now, R5 can only be installed from the welcome screen. Restart the computer from the installation media and choose Install R5 there."), Continue stays gray and Quit is the default button; the worker also refuses before it writes |
| Media starts at the welcome screen (owner, 7 Dec 2026) | The installation media starts at the welcome screen on every start, also after "Try R5" wrote `Locale settings`: R5's `data/launch/user` (`distro/rest/data/launch/user`) adds the live-medium marker `/boot/system/settings/r5-live-medium` to Haiku's condition. The installer does not copy that marker, so an installed system goes to Sign in. The language and keymap chosen earlier stay selected |
| One route to install (owner, 7 Dec 2026) | The installer starts only from "Install R5" on the welcome screen of the installation media (FirstBootPrompt, launch target `installer`). It has no Deskbar link (the `DESKBAR_APPLICATIONS` loop in `build/jam/packages/Haiku` skips it), in Try R5 nor on an installed system, and no desktop icon: `data/launch/r5-installer` turns off Haiku's `create-installer-link` job. The program stays in `/system/apps`; started another way (Terminal, a double-click) it shows the red Try R5 note. DriveSetup is unchanged |
| Erase alert, a partition (owner, 7 Dec 2026) | The partition is named once, by its volume name in quotes, or "the partition" when it has none: "Erase “Data” on Internal disk?", "All files on “Data” on Internal disk (93.1 GiB) will be deleted. This cannot be undone.", "I understand that everything on “Data” will be erased." The card titles ("Files") are not used there |
| Open programs | When other programs are open, "Check and install" says so in one small line: save your work first, the computer restarts after the installation. No extra question or button |
| Wi-Fi | The saved networks are the machine file `/boot/system/settings/network/wireless_networks`, not a file in the home (correction of section 5): it is copied to the target when the target has none |
| Disk chosen in advance | Only when one disk can be used (section 7). With two or more, none is chosen and Next stays gray until one is clicked; this differs from mockup picture n2 |
| "Install next to Windows" | The gray card shows only when another system is found on a disk; otherwise screen 1 has two cards. It names every system found (P22: "Install next to Windows and Ubuntu", with three or more "Install next to the other operating systems"), and the disk card and the overview row name them too ("512 GB · Windows and Ubuntu"). The names come from SystemCheck, which the window runs on a thread of its own once per disk layout: it mounts the NTFS and EFI partitions read-only, unmounts them again, and writes nothing. Until it has looked, the card says what the scan found without mounting ("Windows", "Files", "Empty") |
| Texts not in this design | Listed in the pull request of step 1 for the owner to approve before the merge |
| EULA in the mockup | Screen n0 "Before you install" (mockup, approved 7 Dec 2026) is the first screen of the installer window and replaces Haiku's README window: three short paragraphs (in development and keep a backup, the licenses in Settings, What's new), Quit and Continue, no step line |
| Partition mode, safety | "Choose a partition myself" works only on a GPT disk with an EFI partition and no other system on it (Windows, Linux, macOS, ChromeOS, the BSDs and others, by their GPT type, and by what SystemCheck finds when it mounts the NTFS and EFI partitions read-only). Other disks are gray in that mode and the note says they can only be erased for now; the start files of another system are never touched ("gray until step 3"). A partition whose contents cannot be read shows "Unknown contents" and always gets the erase alert. An empty partition gets the BFS type before it is formatted. New partitions start and end on a 1 MiB boundary. The worker checks the same rules and the minimum size again before it writes. Since 14 Dec 2026 the free space of a disk whose only other system is Windows can be used too (section 18) |
| Progress bar (owner, 7 Dec 2026) | Haiku's `BStatusBar`: the step ("Copying files", "Setting up recovery") and the time left stand above the bar, not under it as in mockup pictures n5 and n5r. No amount of gigabytes: it means nothing to the user installing (owner, 8 Dec 2026) |
| One install path (lead review, 7 Dec 2026) | Haiku's own path is gone from the build: `_PerformInstall()`, `InstallEFILoader()`, `ScanDisksPartitions()` and its visitors, `PartitionMenuItem`, `PackageViews` (optional packages) and the boot sector message. `_CopySystem()` is the one copy of the medium and `_WriteLoaderTo()` the one EFI loader path. `sudo_server` no longer answers `kMsgSudoFinishInstall` (only that path used it); the number stays reserved |
| Time left | Through Haiku's `BDurationFormat` in whole minutes ("About 5 minutes left"), as Tracker's copy window, so every language has its own plural; "Less than a minute left" under a minute |
| Account names | The login name and the real name are checked with libr5admin's rules (`r5_admin_valid_login_name()`, `r5_admin_valid_real_name()`) in the window, in the worker before the disk is touched, and in `sudo_server`. Refused login names: `root`, `sshd`, `ftp`, `nobody`, `guest`, `shared`, `admin` and `user` (the union of the old lists) |
| Reuse (owner, 7 Dec 2026) | Sizes use Haiku's `string_for_size()`, the same notation as DriveSetup and Tracker ("476.9 GiB" where the mockup shows "512 GB"). The login rule and the suggestion are libr5admin's `r5_admin_valid_login_name()` and `r5_admin_suggest_login_name()`, also used by Settings, Sign in and `sudo_server`. The account on the new disk keeps its own request in `sudo_server` (`kMsgSudoInstallAccount`): the registrar path of Users & Accounts only changes the running system. `BChoiceCard` stays a `BControl` like `BRadioButton`; its icon is kept by `BControl::SetIcon()` as in `BButton`, and the card face, the corners and the line breaking are shared with `BCard` and `BActionCard`. Single files (settings, the fallback loader) are copied with Haiku's `BCopyEngine`. The pebble is `r5_pebble_bitmap()` from `R5Pebble.h`, the one pebble source (docs/ICONS.md, "The pebble") |

## 16. Recovery partition (owner, 8 Dec 2026)

Asked while planning test builds for the X1 Carbon (`docs/design/X1-TEST-UPDATER.md`): the rescue volume planned there for the X1 becomes a recovery partition that the installer makes on every computer. Design only; nothing is built.

| Topic | Choice |
|---|---|
| When | Now, as a step of the installer work, after the open installer pull requests, so it does not clash with them |
| Size | 6 GB (owner, 10 Dec 2026, [#5199](https://github.com/r5-operating-system/r5os/issues/5199); 14 GB until then, so "Erase this disk" now also works on smaller disks). It holds the recovery system, which is at most the medium's BFS volume (`HAIKU_IMAGE_SIZE = 2048`, 2 GB, in `distro/UserBuildConfig`), plus one update of it, which keeps the replaced packages until it is done: at most 2 × 2 GB = 4 GB, so 2 GB stays free. A larger `HAIKU_IMAGE_SIZE` must be checked against this size first (`R5RecoveryPartition.h`). A 14 GB recovery partition of an earlier R5 is still used again |
| What it does | It starts an R5 that updates never change, also when the normal R5 no longer starts. From there: go back to an earlier state of the normal R5, install R5 again from the package server without erasing your files, and copy your files to a USB drive. With Wi-Fi |
| Boot menu | "R5 Operating System, recovery…" under Advanced options, next to "previous state…" and Safe mode (section 14, B5). The main menu stays as it is. The loader also starts it by itself when the boot counter of `docs/design/X1-TEST-UPDATER.md` finds that the normal R5 failed twice |
| What it holds | The last build that started without problems on this computer. Nothing else changes it (owner, 8 Dec 2026: "the last working build must be here") |
| Locked down, as Windows does | Only the update service (uid 0) replaces the recovery build, and only with a build whose start the boot counter confirmed and whose signature it checked. The normal R5 does not mount it, or mounts it read-only. The recovery system runs read-only; what it needs to write stays in memory. It has no network services (no SSH); Wi-Fi only fetches, with the signature check |
| Administrator first, as macOS | Nothing works before an administrator of the R5 on this disk signs in, except Restart (owner, 8 Dec 2026). The passwords are checked against that R5's accounts (Argon2id, libr5security). Without disk encryption this is a lock on the door, not a safe: a USB stick can still read the disk. That is said honestly in the docs |
| Forgot your password | "Erase everything and install R5 again…" works without a password, with the red erase confirmation (tick first, Cancel is the default). It installs the build that recovery holds (owner, 8 Dec 2026, like erasing a Mac) |
| Copy files | One USB stick or external drive: its card uses the full width. Two or more: two cards per row (owner, 8 Dec 2026) |
| The pill | Terminal, DriveSetup, Wi-Fi, language, keyboard and Restart (owner, 8 Dec 2026, see the decisions after the mockup below). Terminal and DriveSetup run as root there, so they stay gray until an administrator has signed in |
| Clearly recovery | A dark desk, Haiku's yellow window tab on the panel with "Recovery mode · R5 Operating System", Haiku's warning icon in an orange square on the desk at the top left, and "RECOVERY MODE" in amber above every title (owner, 8 Dec 2026: it must be very clear) |
| Mockup | Approved by the owner, 8 Dec 2026. `docs/design/installer-mockup/installer.html`, screens `r0` to `r6` (README there). The welcome screen's cards with real Haiku icons: Clock, SoftwareUpdater, the home folder, the lock |

Facts behind it:

- Disk layout today: GPT, EFI (FAT32, 300 MiB), BFS for the rest (section 5, `r5_prepare_whole_disk()`). The recovery partition would be one more BFS partition at the end of the disk.
- BFS can shrink in Haiku's code (`haiku/src/add-ons/kernel/file_systems/bfs/ResizeVisitor.cpp`, `fShrinking`), but that path has never been tested in R5. Making the partition at install time avoids relying on it.
- The update service, the boot counter and the "offline" install to another volume are planned in `docs/design/X1-TEST-UPDATER.md`; the recovery partition uses the same pieces.

Open, for the owner before the build brief:

1. Decided (owner, 8 Dec 2026): every install mode makes it, "Choose a partition myself" too, which then asks for 6 GB more (14 GB until 10 Dec 2026).
2. The smallest disk (10 Dec 2026): R5 needs what the medium uses plus a fifth, at least 4 GB, its EFI partition included; with recovery, 6 GB more, plus the partition map and the 1 MiB boundaries. With today's medium that is 9.73 GB for "Erase this disk" (`install_erased_disk_needed()`). A gray disk or partition card says so: "Too small: R5 needs at least 9.73 GB" behind its line; in "Choose a partition myself" a disk without a large enough partition or free space says "No room: R5 needs a partition or free space of at least …" (owner, 10 Dec 2026, #5199). Another system or a missing EFI partition stays in the note under the disks.
3. Decided (owner, 8 Dec 2026): recovery holds the last build that started fine, replaced only by the update service (row "Locked down" above). "Restore R5 Operating System" (screen title, owner, 8 Dec 2026) shows a choice (owner, 8 Dec 2026): "Last known good configuration", the version recovery holds (chosen, no internet), and, when online and newer, "Recover with the latest version" from the package server (screen `r4`; texts by the owner, 8 Dec 2026). The line under each card is only the version, as About R5 writes it: "R5 Operating System 2026.2 Build 10101".
4. The texts: the menu line, the installer's description of the layout, and the recovery screens.

### How recovery works (technical design, 8 Dec 2026)

The design of 8 Dec 2026, built since (`distro/rest/src/apps/recovery`). Lines marked *exists* name code that was in the tree before it.

**1. The partition (installer).**
- `r5_prepare_whole_disk()` (`distro/rest/src/apps/installer/DiskPreparation.cpp`, *exists*) makes GPT, the EFI partition (FAT32) and one BFS partition. It gets one more step: a BFS partition of 6 GB (14 GB until 10 Dec 2026) at the end of the disk, named "R5 Recovery", with the R5 data in the BFS partition before it. "Choose a partition myself" asks for a second partition of at least 6 GB, or for 6 GB of free space next to the chosen one.
- The partition gets its own GPT type GUID (an R5 GUID, new, in the same table as the boot counter's EFI variable GUID), so DriveSetup, the installer and mount_server can tell it from an ordinary BFS volume by type, not by name.
- After "Copying files" the installer copies the same system packages and the same loader to it: the step "Setting up recovery" above the blue bar (screen `n5r`). The bar covers both copies. It does not copy the account's home, accounts or settings. It writes `system/settings/r5-recovery` there, a marker like `r5-live-medium` (`distro/image/r5_late_live_medium`, *exists*), which the recovery system reads to know what it is.

**2. Starting it (boot loader).**
- The loader's Advanced options get "R5 Operating System, recovery…" next to "previous state…" (`distro/kernel/src/system/boot/loader/menu.cpp`, the previous-state item at :948 and :1733, *exists*). It boots the volume with the recovery type GUID on the same disk.
- Order when R5 does not start (boot counter of `docs/design/X1-TEST-UPDATER.md`, an EFI variable under the R5 GUID): first failed start, the next start uses the previous state; second failed start, the loader starts recovery by itself and says why on the first screen. A confirmed start clears the counter.
- Recovery boots with the packagefs of its own volume, so a broken package on the main volume cannot reach it.

**3. Kept unchanged ("locked down").**
- Recovery runs read-only: the boot volume is mounted read-only and the places that must be written (`/var`, `/tmp`, the settings that the session writes) live in memory. That is the same need as the live medium ("Try R5", `r5_is_live_medium()` in `distro/admin/R5Admin.cpp:1197`, *exists*); whether the live medium already has a full in-memory write layer must be checked before the build brief. If it does not, this is new kernel or VFS work, the largest piece of this design.
- The normal R5 does not mount the recovery partition: mount_server skips the recovery type GUID (new rule), and DriveSetup shows it gray with a lock. Only the update service may mount it, read-write, for the refresh in point 5, and unmounts it afterwards.
- No network services: in recovery net_server starts no SSH, FTP or telnet (launch condition on the `r5-recovery` marker, the same pattern as the `r5-live-medium` condition in `distro/rest/data/launch/user`, *exists*). Wi-Fi fetches only, and every download is checked against the R5 signature (point 5).

**4. Signing in (administrator first).**
- The recovery app mounts the main BFS volume read-only and reads its account and password files. The password is checked with the Argon2id `crypt()` back end of libr5security (`distro/security/R5Security.h`, `PasswordHash.cpp`, *exists*). Only an account that is an administrator on the main R5 opens the actions. Nothing is written to the main volume by signing in.
- "Erase everything and install R5 again…" needs no password; the red confirmation guards it.
- Terminal and DriveSetup in the pill run as root, so they stay gray until an administrator has signed in.

**5. Keeping it current (update service).**
- After a start that the boot counter confirmed, and only then, the update service (uid 0) copies that build to recovery: mount the recovery partition read-write, install the same system packages offline into it (the same "offline install to another volume" as in `docs/design/X1-TEST-UPDATER.md`, through package_daemon on that volume), check every package's sha256 against the signed list, write the loader, unmount. If any step fails, the old recovery build stays: the new packages go into a new state first and become active only when all are there (the package_daemon transaction, *exists*, `CommitTransactionHandler.cpp`).
- Nothing else writes there: no other program, not an administrator from Terminal in the normal R5 (mount_server does not mount it), not the recovery system itself (read-only).

**6. The actions.**
- *Roll back updates* (`r3`): lists the main volume's earlier states (`administrative/state_<date>`, *exists*; three kept, section 16 of `X1-TEST-UPDATER.md`). Since 23 Dec 2026 the packages of the chosen state become the newest again (`r5_update_install_offline()`), as "Go back to before" in Settings does, so it also works without EFI and lasts longer than one start. What runs now is kept as an earlier state, and the boot counter (`docs/BOOT-TRY.md`) is removed, so the loader does not start another state.
- *Restore R5 Operating System* (`r4`): installs offline, onto the main volume, either the packages that recovery holds ("Last known good configuration") or the newest signed build from the package server ("Recover with the latest version"). Only `system/` is replaced; `home/` and the settings stay ("Replaced: System files", "Kept: Your files and settings").
- *Copy files* (`r5`): mounts the main volume read-only and copies the signed-in administrator's choice to a USB drive or external disk (a Tracker-style copy, no new copy engine).
- *Erase everything and install R5 again* (`r6`): re-initializes the main BFS partition (the installer's own initialize code), installs the recovery build onto it offline, and starts the first-start setup there. The recovery partition and the EFI partition stay.

**7. What runs in recovery.**
- One full-screen recovery app, started like FirstBootPrompt (`distro/rest/data/launch/user`, *exists*), on the dark desk with the yellow tab (screens `r0` to `r6`). No Tracker desktop, no Deskbar menu: the Deskbar runs in the compact pill with Terminal, DriveSetup, Wi-Fi, language, keyboard and Restart.

Open technical questions for the build brief: the in-memory write layer (point 3), the GPT type GUID and the mount_server rule, and whether package_daemon can install offline into a volume that is not the boot volume as it stands or needs a new call.

### Decided and built (8 Dec 2026, the recovery pull request)

The owner's decisions after the mockup (8 Dec 2026):

| Topic | Decision |
|---|---|
| Wi-Fi | An item in the recovery pill, as in the installer's pill ("so it stays the same as the rest") |
| Language and keyboard | Items in the recovery pill. They start with the language and keymap of the R5 on the disk |
| Restore | Keeps the programs the user installed, as macOS does; only R5's own packages are put back |
| The app | A program of its own, Recovery (`distro/rest/src/apps/recovery`), drawn with the installer's views |
| Erase | The installer's own initialize and copy code. Restore waits for the offline install of `docs/design/X1-TEST-UPDATER.md` |
| Boot volume list | The recovery partition is not in the loader's "Select boot volume" list; only its own item starts it |
| Type | A new R5 GPT type GUID |

The pill therefore holds Terminal, DriveSetup, Wi-Fi, language, keyboard and Restart. That replaces "Terminal, DriveSetup and Restart, nothing else" of the mockup (lead, 8 Dec 2026: the decision sets what is in the pill, the mockup how it looks). From left to right: Terminal and DriveSetup with their symbols and names, a separator, language, keyboard and Wi-Fi drawn by the installer's pill code, a separator, and Restart with the power symbol and its name. No pebble, no battery and no clock.

The answers to the open technical questions:

- **GPT type.** `4C7718A1-CCBB-4D23-844E-96B814CDDDDA`, "R5 recovery"; volume name "R5 Recovery". One header holds it with the size, the marker and the boot flag: `distro/kernel/headers/private/storage/R5RecoveryPartition.h`. The GPT table (`gpt_known_guids.h`) writes the GUID out, because the EFI loader does not see that header.
- **Read-only start.** The kernel already has `write_overlay`, the layer the live medium uses. The loader's item sets the boot flag "r5 recovery"; `vfs_boot.cpp` then mounts only the recovery partition, as `bfs:write_overlay` with `B_MOUNT_READ_ONLY`. Writes stay in memory. Swap is off. If BFS refuses read-only (a log to replay), it mounts it the ordinary way once and says so in the syslog.
- **mount_server.** Skips the recovery type everywhere. In recovery it also mounts no fixed disk; the Recovery app mounts the R5 volume read-only itself. Tracker's Mount menu and `mountvolume -all` skip the type too; DriveSetup shows it gray with a lock, and its Format, Change, Delete, Mount and Unmount stay off.
- **Copy files to FAT or exFAT.** Such a drive holds no attributes, so each home becomes one zip file with its attributes, links and names (owner, 23 Dec 2026; `HomeArchive.cpp`, Archive Kit option `"attributes"`). The drive is not formatted. FAT ends a file at 4 GB: a larger home becomes "Name.zip", "Name 2.zip" and so on, each a whole zip, and a single file that is too large is named before anything is copied. A drive with attributes gets ordinary folders.
- **Offline install.** package_daemon cannot install into a volume that is not packagefs; that call belongs to the X1 updater: `r5_update_install_offline()` in libr5update (13 Dec 2026, `docs/LIBR5.md`, "Update service"), which the update service already uses to copy a confirmed build to recovery. Since 23 Dec 2026 Recovery calls it for Roll back and Restore (`SystemRestore.cpp`): it unmounts the R5 volume, mounts it read-write at a folder of root's own, replaces the packages, unmounts it and mounts it read-only again. "Recover with the latest version" is still a stub in `RecoveryActions.cpp`. The second card of `r4` stays hidden, because there is no check for a newer build yet. "Started by itself" (`r1a`) shows when the boot counter says so; that call is a stub too.
- **Starting it.** `distro/rest/data/launch/user` starts the target `recovery` (the pill with `--installer --recovery`, and Recovery) when `system/settings/r5-recovery` exists, and then neither Sign in nor the welcome screen.
- **Signing in.** `r5_admin_volume_administrators()` and `r5_admin_verify_volume_password()` in libr5admin read another volume's accounts (`docs/LIBR5.md`).
- **The installer's partitions.** Erasing a disk makes EFI, R5, and the recovery partition of 6 GB (14 GB until 10 Dec 2026) at the end (`r5_create_r5_and_recovery()`). "Choose a partition myself" uses the recovery partition of an earlier R5 on that disk again (`install_find_recovery()`); without one, the chosen free space or partition must be 6 GB larger than R5 needs, and the recovery partition takes its end. A chosen partition is then deleted and the two are made in its place. The disk and partition cards follow the same rule, and the recovery partition shows as a gray "R5 recovery" card. A card that is gray for its size says how much is needed, with the number of the same rule (`install_erased_disk_needed()`, `install_partition_needed()`, #5199).
- **Setting up recovery.** After R5's copy, `WorkerThread::_SetUpRecovery()` formats the recovery partition, copies the same system with the same filter, puts the accounts back as the image ships them (the accounts made on the medium leave passwd, group and shadow, as sudo_server leaves them off a new disk, and the image account `user` has no password again), replaces net_server's `system/settings/network/services` with one that starts nothing (the installed file is kept as `services.r5-installed`), and writes the marker. The marker also names the R5 it belongs to, by the place and size of its partition (`r5-partition=<offset>+<size>`, 23 Dec 2026), because a recovery partition that is used again is not always right after its R5. sshd comes from that services file, not from a launch job. The installer's bar covers both copies; its text reads "Setting up recovery" for the second.
- **Erase.** Recovery runs the installer's own worker (`WorkerThread::StartR5Erase()`): it formats R5's partition, copies the recovery system onto it without the marker, puts the installed services file back, makes it bootable, and asks for the first-start package processing. The EFI partition and the recovery partition stay. R5 then starts with the image's accounts and asks for a first password. Since 23 Dec 2026 Recovery reads and erases only the partition its marker names; a marker from before that names none, and then it is the partition right before the recovery partition (`install_recovery_r5_partition()`). It never tries other BFS partitions: those are other systems. The language and keyboard of recovery and the time zone and clock of the old R5 come along.

## 17. Location and keyboard (owner, 10 Dec 2026, issue #5222)

Since 23 Dec 2026 this step comes before the account (owner): the password is typed on the keyboard that Sign in uses. If the keyboard changes after that, from this step or from the pill, the password is cleared and asked again. Until then it was the last question before "Check and install". Screen `n3t` of the mockup ("Choose your location and keyboard", step "4 Location", now 3; the owner chose the word Location over Time), and `n3s` while searching. The step line has six steps: How, Disk, Location, Account, Check, Install.

| Topic | Decision |
|---|---|
| Location | The time zone list of the Time preference (regions, countries, and the zones of a country with more than one), with a search field: a city, country or region typed keeps only what matches. The chosen zone's name stands under the list ("Netherlands (Amsterdam)"), without a clock: the computer's clock may not be right before the installation |
| First choice | UTC (`Etc/GMT`, under `<Other>`); no guess from the language |
| Set the time automatically | A tick, on. Off writes `system/settings/networktime settings` with "synchronize at boot" off; on leaves the file away (the system job `update-time`, `data/launch/r5-time`, runs when it is missing) or turns it on in a file the copy brought along |
| Hardware clock | Local time only when R5 is installed next to Windows (since 14 Dec 2026: free space on a disk with Windows, through either card); `RTC_time_settings` says `gmt` or `local` |
| Keyboard | The pill's keymap list, with the keymap in use chosen (the language's, else US-International). A choice is used at once, as in the pill; the pill and the step follow each other (`B_KEY_MAP_LOADED`). The installation copies it to Sign in, and new accounts start with Sign in's |
| Check and install | Two rows with Change: Location ("Netherlands (Amsterdam) · set automatically") and Keyboard. The Settings row keeps the language and Wi-Fi |
| Try R5 | Unchanged: it asks nothing and keeps GMT |
| No bottom line | The owner removed "The keyboard is also used at Sign in and for new accounts." |

How it is built:

- `TimeZoneList.cpp` in R5's copy of the Time preference holds the list that `TimeZoneView::_BuildZoneMenu()` built, moved as it was, plus the filter (`BPrivate::FillTimeZoneList()`). Time and the installer both call it; the installer compiles it with `TimeZoneListItem.cpp` and `TimeZoneListView.cpp`, as the pill compiles the Keymap preference's `Keymap.cpp`.
- The keymap list moved from Deskbar's `InstallerItems.cpp` into `LanguageKeymap.cpp` (`GetKeymaps()`, `CurrentKeymapName()`), so the pill and the step show one list.
- The zone is not set on the running system: it is written to the new disk by `r5_set_clock()` in the settings stage: `Time settings` (the Locale Kit's file, `"timezone"`) and `RTC_time_settings` in root's settings, which launch_daemon's `InitRealTimeClockJob` reads at start, and the same two files in the person's settings, which Time reads. Recovery's Erase takes the zone and clock of the old R5 along (23 Dec 2026); when that R5 cannot be read, it writes none of these.

## 18. Next to Windows in free space (owner, 14 Dec 2026, #4577)

Roadmap Near term 9, step 4 without shrinking and step 5. Windows Boot Manager cannot start another system, so the menu is R5's.

| Topic | Decision |
|---|---|
| Which card | "Install next to Windows" can be chosen when a disk has Windows as its only other system and an EFI partition. It lists only that disk, and on it only the free space and, since 23 Dec 2026, R5's own partition when an earlier or stopped installation left one right before its recovery partition (`install_is_earlier_r5()`); Windows' partitions stay gray. When Windows is hibernated or was shut down with Fast Startup the disk is gray and the note explains Shift + Shut down; the worker checks that again, and also that R5's start file fits on the EFI partition, before it writes anything. "Choose a partition myself" may use the same free space. Without room, the disk note says to shrink Windows in Disk Management and start the installer again. No NTFS shrinking in this round. Erasing a Windows disk stays as it was |
| Windows' files | Never changed: not `EFI/Microsoft`, and not `EFI/BOOT/BOOTX64.EFI`, which is Windows' copy. R5's loader is `EFI/R5/R5X64.EFI` (`R5AA64.EFI`, `R5RISCV64.EFI` on the other targets), as Linux uses `EFI/ubuntu` or `EFI/systemd`. On a disk with R5 alone the fallback path stays as before |
| Start entry | The existing `r5_efi_add_boot_entry()` (`docs/EFI-RUNTIME.md`) with `\EFI\R5\R5X64.EFI`: "R5 Operating System" first in `BootOrder`, Windows' entry kept, `BootNext` once. F12 (the firmware's menu) still lists Windows Boot Manager |
| No entry | When the variables cannot be written (Safe mode, firmware without `SetVariable` after boot), Done shows one PowerShell line to type once in Windows as administrator: `bcdedit /copy '{bootmgr}' /d 'R5 Operating System'`, then `/set <id> path \EFI\R5\R5X64.EFI` and `/set '{fwbootmgr}' displayorder <id> /addfirst`. Done does not restart by itself then |
| Before Install | The backup tick, and a note: "If Windows uses BitLocker, have your recovery key ready. R5 doesn't change Windows, but Windows may ask for the key the first time it starts from R5's menu." R5 never writes to a BitLocker volume |
| Menu | As built on 7 Dec (B4, B5): "R5 Operating System", "Windows", "Advanced options…" with the previous state, recovery and Safe mode. The "Windows" line only when `\EFI\Microsoft\Boot\bootmgfw.efi` is on an EFI partition; it is started with `LoadImage()`/`StartImage()`, and a failure goes back to the menu |
| Default and wait | Windows after 10 seconds. Stored in the EFI variable `R5BootMenu` under R5's vendor GUID (`83004fc5-24e6-4807-a24b-1f64ea99fee0`), 16 bytes (`<drivers/r5_boot_menu.h>`): magic "R5BM", version 1, size 16, default (0 the other system, 1 R5), wait 1 to 60 seconds, the rest 0; attributes non-volatile, boot service and runtime access. A missing or wrong variable means Windows, 10 seconds. The loader reads it; Settings writes it later (B9, #4992), which needs the name in the `efi_vars` driver's list and a sudo_server request |
| Update service | Updates `EFI/R5/R5X64.EFI` when it exists, otherwise the fallback only when it is a loader of Haiku's family (`r5_is_haiku_loader()`); another system's loader is never replaced |

Compared with Linux and the UEFI specification:

- Entry: the short form `efibootmgr -c` writes (hard drive node and file path, `LOAD_OPTION_ACTIVE`), first in `BootOrder`, as Ubuntu's `grub-install` does.
- Chain-loading Windows: a device path to `LoadImage()` so the firmware reads and checks the file, a 5-minute watchdog before `StartImage()` (UEFI 2.x, section 3.1.2), as systemd-boot does. GRUB's `chainloader` reads the file into a buffer and checks it through shim.
- Not built: shim's `fallback.efi` with `BOOT*.CSV`, which recreates a lost entry from the fallback path; R5 cannot use the fallback path next to Windows. systemd-boot's "Reboot into firmware" (`OsIndications`).
- Windows, or a firmware update, may put Windows Boot Manager first again. Then the firmware's menu (F12 on most computers) reaches R5; R5 does not put its entry back yet.
- BitLocker with Secure Boot off seals to PCR 0, 2, 4 and 11; R5's loader in the chain changes PCR 4, so Windows may ask for the recovery key when started from R5's menu. Reasoning from the TPM profile, not tested.
