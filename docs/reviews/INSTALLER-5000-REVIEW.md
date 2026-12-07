# Review of PR #5000: Installer step 1

- **PR reviewed:** `r5-operating-system/r5os#5000` ("Installer - a new installer that can erase a disk and set up your account"), head commit `a6413f2f2423` (`claude/installer-build-9e647b`).
- **Scope:** Code review only. No code in PR #5000 was modified, built, or booted.
- **Specification checked against:** `AGENTS.md`, `docs/design/INSTALLER.md` (including section 0 and section 15), `docs/design/installer-mockup/installer.html` and `screens/n0`–`n6`, `n4a`, `n5e`, `docs/LIBR5.md`, `docs/APPEARANCE-KIT.md`, `docs/r5book/`, and Haiku's storage/VFS/installer implementation.

---

## Findings (ranked most severe first)

### 1. [Critical] Non-root installation fails with `B_NOT_ALLOWED` on mount/unmount — after erasing the disk

- **Where:** `distro/rest/src/apps/installer/WorkerThread.cpp:1757-1766`, `1143-1147`, `1203`, `1380`, `1499`, `1717`, `1660-1698`
- **What is wrong:** When `geteuid() != 0` (launching Installer from a signed-in desktop session, such as Try R5 or an installed system), `_PerformR5Install()` calls `BAdminKit::BAdminRequest::Go()`, which grants team elevation for `r5_admin_send()` services (`sudo_server`) but **does not** change the installer process's `euid`. `WorkerThread` then calls `BPartition::Unmount()` (`fs_unmount_volume` -> `_user_unmount`) and `BPartition::Mount()` (`fs_mount_volume` -> `_user_mount`) directly in the unprivileged installer process. In Haiku's VFS (`haiku/src/system/kernel/fs/vfs.cpp`), both `_user_mount()` and `_user_unmount()` enforce `if (geteuid() != 0) return B_NOT_ALLOWED;`. In addition, `_CarrySettings()` (`WorkerThread.cpp:1660-1698`) runs after `_CopySystem()` (`kMsgSudoFinishInstall`) and `_CreateAccount()` (`kMsgSudoInstallAccount`) as the unprivileged caller, so writing to `target/home/config/settings` and reading root-only `/boot/system/settings/network/wireless_networks` can also fail with `B_PERMISSION_DENIED` or leave files with the wrong owner.
- **Scenario:** A person signs into Try R5 (where `geteuid() >= 1000`), opens Installer, selects an unmounted or blank second disk, ticks the backup box, confirms "Erase and install", and clicks **Yes** at the administrator prompt. `_UnmountAll()` has nothing to unmount, so `_PrepareWholeDisk()` erases the disk and commits the new GPT, EFI FAT32, and BFS partitions (`changed = true`). Immediately afterward, `_MountPartition(bfsID, targetDirectory)` calls `partition->Mount()`, which fails with `B_NOT_ALLOWED`. The person sees the failure screen after their disk has already been wiped. If the target disk had any mounted partition, `_UnmountAll()` fails immediately with `B_NOT_ALLOWED` and installation from Try R5 is impossible. The same failure also hits `_WriteFallbackLoader()` when mounting the EFI partition.
- **Rule / spec broken:** `docs/design/INSTALLER.md` section 15 ("Started from Try R5"), `AGENTS.md` (Multi-user: "Privileged work through a checked helper"), and disk safety (failure paths).
- **Fix:** Route privileged disk unmount/mount, EFI loader write, finish script, and settings copy through a checked uid-0 helper (`sudo_server` via `r5_admin_send()` with `r5_admin_sender_elevated(sender)`), or verify every operation's privilege requirement before writing anything to the disk.

---

### 2. [Critical] Account validation in the UI and `sudo_server` disagree — disk is erased before the account is rejected

- **Where:** `distro/rest/src/apps/installer/InstallWindow.cpp:142-159`, `1059-1066` vs. `distro/sudo/SudoServer.cpp:513-532`, `624-637`
- **What is wrong:** `InstallWindow` and `SudoServer` have two separate, conflicting validators:
  1. Reserved usernames: `InstallWindow.cpp:152-153` blocks `{"root", "user", "sshd", "ftp", "nobody", "guest", "shared"}` (allowing `"admin"`), while `SudoServer.cpp:525-526` blocks `{"root", "sshd", "ftp", "nobody", "guest", "admin"}` (rejecting `"admin"`).
  2. Leading underscore: `InstallWindow.cpp:145` forbids leading `_`, while `SudoServer.cpp:517` allows it.
  3. Real name: `InstallWindow::_AccountIsValid()` (`InstallWindow.cpp:1061-1063`) only checks `name.Length() > 0`, whereas `SudoServer.cpp:628-633` rejects `:`, `\n`, `\r`, or `strlen(realName) > 80`.
- **Scenario:** On screen 3 ("Create your account"), the person enters username `admin` (or a name containing `:` or longer than 80 bytes). **Next** is enabled. They review "Check and install", tick the backup box, confirm the erase alert, and wait while the installer erases their disk and copies ~3.6 GB of files. In stage 3 (`_CreateAccount`), `sudo_server` rejects the input with `B_BAD_VALUE` and the installation fails after the disk has been wiped.
- **Rule / spec broken:** Disk safety ("every rule checked again right before writing") and `AGENTS.md` (LibR5 / avoid duplicate divergent validators).
- **Fix:** Share one validation rule (same reserved list, same character and length rules for both login name and real name) between `InstallWindow`, `WorkerThread` (checked before `_PrepareWholeDisk`/`_PreparePartition`), and `SudoServer`. Also consider showing an inline hint or invalid border when a reserved username is typed.

---

### 3. [High] `WorkerThread::_PreparePartition()` does not re-check `ownType`, `IsReadOnly()`, `is_system_part()`, or post-validation size

- **Where:** `distro/rest/src/apps/installer/WorkerThread.cpp:1358-1378`, `1416-1444`, `1262-1291`
- **What is wrong:**
  1. In `R5_INSTALL_PARTITION` (`WorkerThread.cpp:1358-1378`), `_PreparePartition()` checks `content != NULL && strcmp(content, kPartitionTypeBFS) != 0`, but when `content == NULL` (an unrecognized or encrypted partition), it does **not** re-check `ownType` (empty or `"Be File System"` type), `!partition->IsReadOnly()`, or `!is_system_part(partition)` (e.g., `"BIOS boot data"` has `ContentType() == NULL`). It also trusts `choices.GetInt64("minimum", 0)` without enforcing a floor as `_PrepareWholeDisk()` does.
  2. In `R5_INSTALL_FREE_SPACE` (`WorkerThread.cpp:1416-1444`) and `_PrepareWholeDisk()` (`WorkerThread.cpp:1286-1291`), `device.ValidateCreateChild(&offset, &size, ...)` can shrink or adjust `size` to satisfy partition-table constraints, but `size >= minimum` (or `bfsSize >= minimum - efiSize`) is never re-checked after `ValidateCreateChild()`.
- **Scenario:** A partition on a GPT disk changes between scan and install (or is an unformatted `"Windows data"` / `"BIOS boot data"` partition with `ContentType() == NULL`, or a free-space region whose size `ValidateCreateChild()` shrinks below the minimum). `_PreparePartition()` proceeds to call `SetType(kR5BFSType)` and `Initialize(kPartitionTypeBFS)` or creates an undersized partition that fails halfway through copying files.
- **Rule / spec broken:** `docs/design/INSTALLER.md` section 15 ("The worker checks the same rules and the minimum size again before it writes") and disk safety.
- **Fix:** Re-check `!partition->IsReadOnly()`, `!is_system_part(partition)`, `ownType` when `content == NULL`, and a positive floor on `minimum` in `_PreparePartition()`. Re-check the resulting `size` after `ValidateCreateChild()` in both `_PrepareWholeDisk()` and `_PreparePartition()`.

---

### 4. [High] `sudo_server` `kMsgSudoInstallAccount` does not guard against symlink traversal in intermediate directories of `targetRoot`

- **Where:** `distro/sudo/SudoServer.cpp:611-645`, `535-604`
- **What is wrong:** `handle_install_account()` verifies `lstat(targetRoot, &targetStat)` has `targetStat.st_dev != bootStat.st_dev`, and `read_lines()` / `write_lines()` pass `O_NOFOLLOW` when opening `passwd`, `group`, `shadow`, and `.r5-installer`. However, `O_NOFOLLOW` only prevents the **final** path component from being a symlink; it does not prevent `targetRoot/system`, `targetRoot/system/settings`, or `targetRoot/system/settings/etc` from being symlinks pointing into `/boot/system/settings/etc`. `rename()` also follows intermediate symlinks.
- **Scenario:** Any elevated caller (or a crafted/corrupted target filesystem containing a symlink at `system/settings/etc -> /boot/system/settings/etc`) sends `kMsgSudoInstallAccount` pointing to a mount point on another device. `targetStat.st_dev != bootStat.st_dev` passes, and `sudo_server` overwrites the running system's `/boot/system/settings/etc/{shadow,group,passwd}`.
- **Rule / spec broken:** Privilege safety ("the new `sudo_server` request only does what it must", `SudoProtocol.h:44` "never `/boot`").
- **Fix:** Verify the `etc` directory itself (`lstat` each component or `realpath()` of `etc` and verify `etcStat.st_dev == targetStat.st_dev && etcStat.st_dev != bootStat.st_dev`, and open with `openat()` using `O_NOFOLLOW` on each step).

---

### 5. [High] `InstallPulse::Draw()` uses `B_CONSTANT_ALPHA` on an `RGBA32` bitmap, turning the pulsing pebble into a black square

- **Where:** `distro/rest/src/apps/installer/InstallViews.cpp:508-516`
- **What is wrong:** While pulsing (`fAlpha < 255`), `InstallPulse::Draw()` sets `SetBlendingMode(B_CONSTANT_ALPHA, B_ALPHA_OVERLAY)` and `SetHighColor(0, 0, 0, fAlpha)` and calls `DrawBitmap(fPebble, where)`. In Haiku's `app_server`, `B_CONSTANT_ALPHA` uses `HighColor().alpha` **instead of** the bitmap's per-pixel alpha channel. Because `fPebble` is a `B_RGBA32` bitmap whose transparent corners and inner wave hole have `RGBA = (0, 0, 0, 0)`, drawing it with `B_CONSTANT_ALPHA` renders the entire 132×132 bounding box and the wave hole as a pulsing translucent black square.
- **Scenario:** On screen `n5` ("Installing R5 Operating System") with the compositor and Animations enabled, as soon as the pulse timer ticks, a dark square flickers around the circular pebble and fills its white/transparent wave cutout.
- **Rule / spec broken:** `docs/design/INSTALLER.md` section 0 & section 11, mockup screen `n5-glass.png`.
- **Fix:** Keep `B_PIXEL_ALPHA` / `B_ALPHA_OVERLAY` and scale the alpha channel of a scratch `B_RGBA32` copy of `fPebble` by `fAlpha` before `DrawBitmap()` (or pre-render/blend with per-pixel alpha preserved).

---

### 6. [High] `InstallStepLine` and `InstallProgress` never adopt parent colors, painting solid white strips across the panel

- **Where:** `distro/rest/src/apps/installer/InstallViews.cpp:313-402`, `539-646`
- **What is wrong:** Neither `InstallStepLine` nor `InstallProgress` overrides `AttachedToWindow()` to call `AdoptParentColors()` (or `SetViewUIColor(B_PANEL_BACKGROUND_COLOR)`). A plain `BView` defaults to solid white (`{255, 255, 255}`) as its `ViewColor()`. By contrast, `InstallHeader` (`InstallViews.cpp:217`) and `InstallPulse` (`InstallViews.cpp:431`) do call `AdoptParentColors()`.
- **Scenario:** On screens `n0`–`n6`, the step line (`1 How › 2 Disk › …`) and the progress bar area on `n5` draw as bright white horizontal rectangles on top of the light grey/blue panel, in dark mode as blinding white bands, and on a glass panel (step 2) as opaque white strips blocking the blur.
- **Rule / spec broken:** `docs/design/INSTALLER.md` section 0 & section 12, `docs/APPEARANCE-KIT.md` ("Before you design a window"), mockup screens `n0`–`n6`.
- **Fix:** Override `AttachedToWindow()` in both `InstallStepLine` and `InstallProgress` (and in container views in `InstallWindow` if needed) to call `AdoptParentColors()` and handle `B_COLORS_UPDATED`.

---

### 7. [High] `BAccentButton::MessageReceived(B_FONTS_UPDATED)` wipes `SetDestructive(true)` back to blue

- **Where:** `distro/ui/AccentButton.cpp:195-199`, `251-261`
- **What is wrong:** `BAccentButton::SetDestructive(true)` stores the destructive flag in `_reserved[0]` (`AccentButton.cpp:270`). However, when `BAccentButton::MessageReceived()` receives `B_FONTS_UPDATED` (`AccentButton.cpp:195-199`), it calls `_Init()`, which loops `for (int32 index = 0; index < 4; index++) _reserved[index] = 0;` (`AccentButton.cpp:259-260`). In addition, `BAccentButton::Archive()` and `BAccentButton(BMessage*)` do not archive or restore `"r5:destructive"`.
- **Scenario:** The person opens the erase alert (`n4a`) and a font-size change arrives (`B_FONTS_UPDATED`). The red "Erase and install" button silently turns blue, losing its destructive warning visual. Likewise, an archived `BAccentButton` loses its destructive state.
- **Rule / spec broken:** `docs/LIBR5.md` ("Accent button"), `docs/APPEARANCE-KIT.md` ("Adding a class": `Archive()`/`Instantiate()` and font size 12/18), mockup screen `n4a`.
- **Fix:** Zero `_reserved` only in the constructors (not in `_Init()`), and archive/restore `"r5:destructive"` in `Archive()` and `BAccentButton(BMessage*)`.

---

### 8. [High] Clicking **Stop** during Prepare, Account, Settings, or Start does not stop the installation

- **Where:** `distro/rest/src/apps/installer/InstallWindow.cpp:1334-1351`, `distro/rest/src/apps/installer/WorkerThread.cpp:1784-1842`
- **What is wrong:** `_AskToStop()` deletes `fCancelSemaphore` when the person confirms "Stop". `WorkerThread` only passes `fCancelSemaphore` to `CopyEngine::CollectTargets()` and `CopyEngine::Copy()`. It never checks whether `fCancelSemaphore` has been deleted before/between `_PrepareWholeDisk`/`_PreparePartition`, `UnzipEngine`, `_CreateAccount`, `_CarrySettings`, `_WriteBootSector`, `_WriteFallbackLoader`, and `_LaunchFinishScript`.
- **Scenario:** The person clicks **Stop** and confirms **Stop** while the installer is preparing the disk, creating the account, copying settings, or writing the boot loader. `InstallWindow` deletes `fCancelSemaphore` and closes the alert, but the window remains on "Installing R5 Operating System" with an unresponsive **Stop** button (because `fCancelSemaphore < 0` makes `_AskToStop()` return immediately), and the installation runs all the way to "R5 Operating System is installed" despite the person stopping it.
- **Rule / spec broken:** Failure/stop paths and user control during installation.
- **Fix:** Check a cancellation helper (e.g. `acquire_sem_etc(fCancelSemaphore, 1, B_RELATIVE_TIMEOUT, 0)` + release, or an atomic flag) between every stage in `_PerformR5Install()`, and disable the **Stop** button once stop has been confirmed.

---

### 9. [High] `DiskList::Scan()` does not fail closed when `/boot` cannot be resolved — the boot stick can appear in the UI

- **Where:** `distro/rest/src/apps/installer/DiskList.cpp:283-311`
- **What is wrong:** If `roster.FindPartitionByMountPoint("/boot", &bootDisk, &bootPartition)` fails, `bootDevice` stays `-1` and `fSource` stays `-1`, but `DiskList::Scan()` continues enumerating all devices and adds every writable disk — **including the boot stick** — to `fDisks` (`device.ID() == -1` is never true). While `WorkerThread::_IsInstallationMedium()` (`WorkerThread.cpp:1111-1121`) does fail closed and refuses to write, the UI still displays the boot stick as an install target and lets the person select it, create an account, and confirm the erase alert before failing.
- **Scenario:** `FindPartitionByMountPoint("/boot")` fails due to a transient disk-device-manager state. The boot USB stick appears as a selectable "USB disk" card on screen `n2`.
- **Rule / spec broken:** `docs/design/INSTALLER.md` answer 5 ("never the stick R5 runs from") and disk safety ("can the boot stick show up as a target").
- **Fix:** If `FindPartitionByMountPoint("/boot", ...)` returns an error in `DiskList::Scan()`, log it and return the error immediately with `fDisks` empty, matching `WorkerThread::_IsInstallationMedium()`.

---

### 10. [High] `B_DEVICE_UPDATE` can mutate disk state while `EraseAlert` is open; `EraseAlert` does not bind the consented target

- **Where:** `distro/rest/src/apps/installer/InstallWindow.cpp:1262-1265`, `1594-1596`, `1630-1637`
- **What is wrong:** `EraseAlert` is opened modelessly via `alert->Show()` while `fScreen == kScreenOverview`. If a `B_DEVICE_UPDATE` arrives while `EraseAlert` is open, `InstallWindow::MessageReceived()` calls `_ScanDisks()` (`InstallWindow.cpp:1635`), which clears and rebuilds `fDisks` and may clear `fChosenDisk`. Worse, `kMsgEraseConfirmed` carries no disk/partition IDs, so `_StartInstall()` installs onto whatever `fChosenDisk` / `fChosenPartition` currently holds without verifying it matches the exact target the person read in the alert.
- **Scenario:** A USB drive is unplugged or attached while the erase alert is on screen. `_ScanDisks()` mutates `fDisks` behind the alert, or a race leaves `kMsgEraseConfirmed` acting on a stale or mismatched selection.
- **Rule / spec broken:** Disk safety ("can it ever write to a disk or partition the person did not choose").
- **Fix:** Put the consented `disk` ID (and `partition` ID or `offset`/`size`, plus `mode`) into the `kMsgEraseConfirmed` `BMessage`, verify in `_StartInstall()` that they match the current selection, and close `EraseAlert` (or ignore `B_DEVICE_UPDATE` / re-check on confirm) if the target disappeared.

---

### 11. [Medium] Installer re-implements four existing UI classes (`BCard`, `BStatusBar`, `BTextView`, and overview `BGridLayout` + `BButton`s)

- **Where:** `distro/rest/src/apps/installer/InstallViews.cpp:139-184` (`InstallCard`), `539-646` (`InstallProgress`), `844-934` (`InstallParagraphs`), `664-838` (`InstallOverviewList`); `distro/rest/src/apps/installer/InstallWindow.cpp:460-470`, `539-551`, `566-578`
- **What is wrong:**
  1. `InstallCard` re-implements `BAppearanceKit::BCard` (`B_CARD_DOCUMENT`). Unlike `BCard` (`docs/LIBR5.md:104`), `InstallCard` does not propagate its face color to child views in `AllAttached()` or on `B_COLORS_UPDATED`, so `fBackupTick` (`BCheckBox`, which uses `B_PANEL_BACKGROUND_COLOR`) inside `tickCard` draws a panel-colored rectangle on the white card, and live theme switches leave stale colors.
  2. `InstallProgress` manually draws a progress bar instead of reusing `BStatusBar` (specified in `docs/design/INSTALLER.md` section 3).
  3. `InstallParagraphs` writes a custom word-wrapping `BView` instead of reusing `BTextView` (which `EraseAlert.cpp:60` already uses), lacks `HasHeightForWidth()` and scrolling, and will clip text at larger font sizes (e.g. 18 pt) or longer translations.
  4. `InstallOverviewList` draws "Change" links directly in `Draw()` and handles only `MouseDown()`, with no `B_NAVIGABLE`, no `KeyDown()`, and no focus ring. `docs/design/INSTALLER.md` section 3 specifies `BStringView`s in a `BGridLayout` with a link-style `BButton` per row.
- **Scenario:** A keyboard-only user on screen `n4` ("Check and install") cannot Tab to or activate any "Change" link. A user at 18 pt font size on `n0` ("Before you install") sees the third paragraph clipped with no scrollbar. Switching to Dark mode leaves `InstallCard` and its children with mismatched light/dark colors.
- **Rule / spec broken:** `AGENTS.md` (LibR5: "Look for an existing implementation in this order: the R5 libraries first, then the Haiku kits... do not write a second one"), `docs/design/INSTALLER.md` section 3.
- **Fix:** Replace `InstallCard` with `BAppearanceKit::BCard`, `InstallParagraphs` with a read-only `BTextView` (in a `BScrollView` if needed), `InstallOverviewList` with a `BGridLayout` of `BStringView`s and navigable `BButton`s (or make the links keyboard-navigable controls), and evaluate reusing `BStatusBar` for progress.

---

### 12. [Medium] `BChoiceCard::Draw()` disabled-icon dimming is dead code, and `BChoiceCard` ignores `B_COLORS_UPDATED` / `B_FONTS_UPDATED`

- **Where:** `distro/ui/ChoiceCard.cpp:541-548`, `distro/ui/ChoiceCard.h:71-90`
- **What is wrong:**
  1. For a disabled card with an icon (`ChoiceCard.cpp:542-546`), `Draw()` sets `SetBlendingMode(B_CONSTANT_ALPHA, B_ALPHA_COMPOSITE)` and then calls `r5_draw_bitmap_1to1(this, fData->icon, dest)`. Per `docs/LIBR5.md:69`, `r5_draw_bitmap_1to1()` unconditionally sets `B_PIXEL_ALPHA` / `B_ALPHA_OVERLAY`, overwriting the blending mode before drawing. (And `B_CONSTANT_ALPHA` on `B_RGBA32` would draw a dark box anyway, as in finding #5.) Disabled disk cards therefore render their icons at 100% opacity.
  2. `BChoiceCard` does not override `MessageReceived()` to handle `B_COLORS_UPDATED` or `B_FONTS_UPDATED`. On a live font-size change, `fData->wrapWidth` stays cached at the old font metrics and the card neither re-wraps nor invalidates its layout.
- **Scenario:** On screen `n2` in partition mode, a disk with another OS is disabled (gray), but its disk icon stays full brightness instead of 50% faded. If the user changes font size or theme while Settings/Installer is open, `BChoiceCard` text wraps at the wrong width or keeps stale layout.
- **Rule / spec broken:** `docs/APPEARANCE-KIT.md` ("Test it in light and dark, at font size 12 and 18"), `docs/LIBR5.md` ("Choice card": "`SetEnabled(false)` draws the card at half strength").
- **Fix:** Dim the icon by drawing a cached/pre-scaled alpha copy (or compositing with `B_PIXEL_ALPHA` onto a half-alpha copy), and override `BChoiceCard::MessageReceived()` to invalidate on `B_COLORS_UPDATED` and reset `fData->wrapWidth = -1`, `InvalidateLayout()`, `Invalidate()` on `B_FONTS_UPDATED`.

---

### 13. [Medium] Glass-breaking opaque `FillRect(bounds)` in `BChoiceCard::Draw()` and `BNote::Draw()`

- **Where:** `distro/ui/ChoiceCard.cpp:479-485`, `509-511`; `distro/ui/Note.cpp:173-176`
- **What is wrong:** Both `BChoiceCard::Draw()` and `BNote::Draw()` fill their entire `bounds` with `B_OP_COPY` using `Parent()->ViewColor()` (falling back to opaque `B_PANEL_BACKGROUND_COLOR` in `BChoiceCard` when the parent is transparent) before drawing `FillRoundRect()`. When placed on a glass window (`set_window_glass(this, true)`), `docs/APPEARANCE-KIT.md:7` forbids painting an opaque background fill over glass. When `radius > 0` (R5 Modern), this paints opaque panel-colored corner triangles over the frosted glass.
- **Scenario:** In step 2 (glass panel) or under R5 Modern, the rounded corners of `BChoiceCard` and `BNote` show opaque light-grey/panel corners instead of the frosted glass behind them.
- **Rule / spec broken:** `docs/APPEARANCE-KIT.md:7` ("Do not paint an opaque fill of its own over the background").
- **Fix:** Do not paint `FillRect(bounds)` over a transparent/glass parent (follow `BAccentButton::Draw()`, which uses `B_TRANSPARENT_BACKGROUND` / `B_TRANSPARENT_COLOR` and draws only the rounded shape).

---

### 14. [Medium] Missing R5Book updates for new `libr5ui` public APIs

- **Where:** `docs/r5book/appearance-cards.html`, `docs/r5book/appearance-controls.html`, `docs/r5book/appearance-kit.html`, `docs/r5book/class-index.html`, `docs/r5book/index.html` (all untouched in PR #5000)
- **What is wrong:** PR #5000 adds `BAppearanceKit::BChoiceCard`, `BAccentButton::SetDestructive()` / `IsDestructive()`, and `BNote::SetKind()` / `Kind()` / `note_kind` to `libr5ui` and documents them in `docs/LIBR5.md` and `docs/APPEARANCE-KIT.md`, but updates no R5Book pages. Also, `docs/LIBR5.md:203` says `BChoiceCard::Archive()` keeps "the title, summary, tag, marker, icon and message", omitting the usage bar (`"r5:system"`, `"r5:used"` archived at `ChoiceCard.cpp:246-250`).
- **Scenario:** A developer consulting the R5Book (or the website, which publishes R5Book daily from `main`) cannot find `BChoiceCard`, `SetDestructive()`, or `SetKind(B_NOTE_ERROR)`.
- **Rule / spec broken:** `docs/LIBR5.md:9` ("A change to a public call here updates its R5Book page in the same change.").
- **Fix:** Add `BChoiceCard`, `BAccentButton::SetDestructive()`/`IsDestructive()`, and `BNote::SetKind()`/`Kind()` to the corresponding R5Book pages and class index in the same PR, and mention the archived usage bar in `docs/LIBR5.md`.

---

### 15. [Medium] `EraseAlert` uses a single-line `BCheckBox` for a wrapping consent sentence, and `BAccentButton` always draws rounded corners

- **Where:** `distro/rest/src/apps/installer/EraseAlert.cpp:76-78`, `82-90`; `distro/ui/AccentButton.cpp:112`
- **What is wrong:**
  1. In mockup `n4a-glass.png`, the consent text `"I understand that everything on Internal disk will be erased."` wraps onto two lines inside the 440 px alert. `EraseAlert.cpp:76` puts that full sentence into a Haiku `BCheckBox`, which never wraps its label. With `B_AUTO_UPDATE_SIZE_LIMITS`, this stretches the alert window well beyond 440 px (especially for longer names like `"I understand that everything on Files on USB disk “Backup” will be erased."`).
  2. `BAccentButton::Draw()` (`AccentButton.cpp:112`) hardcodes `float radius = 4.0f * u;`. In the R5 square look (`docs/design/INSTALLER.md` section 0 & section 12; `installer.html:132` `.r5 .btn{border-radius:0}`), buttons — including "Continue", "Next", "Install", and "Erase and install" — must have square corners (`radius = 0` when `!r5ui_modern_controls()`).
- **Scenario:** On every screen (`n0`–`n6`, `n4a`), the primary blue/red button has rounded corners while the rest of the installer is square, and the erase alert (`n4a`) widens horizontally instead of wrapping the consent text at 440 px.
- **Rule / spec broken:** `docs/design/INSTALLER.md` section 0 ("The installer is built exactly as the mockup... square corners") & section 12, mockup screens `n0`–`n6`, `n4a-glass.png`.
- **Fix:** Use a wrapping label beside an unlabeled `BCheckBox` (or a multi-line checkbox view) in `EraseAlert`, and check `r5ui_modern_controls()` in `BAccentButton::Draw()` so corners are square under the R5 look.

---

### 16. [Medium] Default button (`Enter`) is never set on screens other than `Check and install`

- **Where:** `distro/rest/src/apps/installer/InstallWindow.cpp:685-690`
- **What is wrong:** `_UpdateFooter()` calls `fCancelButton->MakeDefault(true)` on `kScreenOverview` (`n4`) and clears it on other screens, but never calls `fNextButton->MakeDefault(true)` on `kScreenBefore` ("Continue"), `kScreenHow`, `kScreenDisk`, `kScreenPartition`, `kScreenAccount`, `kScreenFailed` ("Try again"), or `kScreenDone` ("Restart now").
- **Scenario:** The person finishes typing their password in "Confirm password" on screen `n3` and presses Enter, or presses Enter on "Before you install" (`n0`) or "R5 Operating System is installed" (`n6`). Nothing happens.
- **Rule / spec broken:** `docs/LIBR5.md:417` (`BAccentButton`: "the main action of a window... `MakeDefault()` and Enter work as before") and keyboard usability across screens `n0`–`n6`.
- **Fix:** Set `fNextButton->MakeDefault(true)` on screens where `fNextButton` is shown and `fScreen != kScreenOverview`, and `fCancelButton->MakeDefault(true)` on `kScreenOverview` (and no default button on `kScreenInstalling`).

---

### 17. [Medium] Password copies in `InstallWindow` and `WorkerThread` are not securely wiped

- **Where:** `distro/rest/src/apps/installer/InstallWindow.cpp:1311-1317`, `distro/rest/src/apps/installer/WorkerThread.cpp:255`, `1601`
- **What is wrong:**
  1. `InstallWindow::_StartInstall()` uses plain `memset(password, 0, size)` on a local `BMessage` right before `choices` goes out of scope, which the compiler is allowed to optimize away as a dead store. (`BSecurityKit::BSecureBuffer::WipeMemory()` exists in `libr5security.so` and is already used in `SudoServer.cpp`.)
  2. `WorkerThread.cpp:255` and `1601` call `message->RemoveName("password")` and `request.RemoveName("password")`. `BMessage::RemoveName()` frees the field buffer without zeroing its contents, leaving the plaintext password in freed heap memory inside the Installer process.
  3. `InstallWindow` also leaves the password inside `fPasswordField` and `fConfirmField` after `_InstallFinished()`.
- **Scenario:** A core dump or heap reuse in Installer after installation contains the user's plaintext password.
- **Rule / spec broken:** `AGENTS.md` (security hygiene / password handling) and `WorkerThread.cpp:254` / `InstallWindow.cpp:1311` stated intent.
- **Fix:** Wipe the `"password"` field buffer in-place with `BSecurityKit::BSecureBuffer::WipeMemory()` (or `explicit_bzero()`) before `RemoveName()` in `InstallWindow::_StartInstall()`, `WorkerThread::MessageReceived()`, and `WorkerThread::_CreateAccount()`, and clear `fPasswordField`/`fConfirmField` on finish.

---

### 18. [Medium] Mounted EFI and target BFS partitions are never unmounted on completion or failure

- **Where:** `distro/rest/src/apps/installer/WorkerThread.cpp:1717`, `1798`, `1839-1842`
- **What is wrong:** `_WriteFallbackLoader()` mounts the EFI partition (`_MountPartition(efiID, mountPoint)`) and returns without unmounting it. `_PerformR5Install()` mounts the target BFS partition (`bfsID`) and only calls `sync()`, never unmounting either partition on success or on failure after mount.
- **Scenario:** An installation fails during stage 3 (Account) or finishes while running from Try R5, or the person closes/restarts later. The newly created EFI partition ("EFI") and target volume remain mounted on the live desktop and can be accessed or left dirty if power is lost.
- **Rule / spec broken:** Clean disk/volume lifecycle on failure and completion.
- **Fix:** Unmount `efiID` at the end of `_WriteFallbackLoader()` (when `_WriteFallbackLoader()` was the one that mounted it), and unmount the target BFS volume after `sync()` on completion or error cleanup.

---

### 19. [Low] Free-space alignment can emit a bogus `"Free space · 0 KB"` card

- **Where:** `distro/rest/src/apps/installer/DiskList.cpp:463-483`
- **What is wrong:** `DiskList::Scan()` filters `size < kSmallestFreeSpace` (16 MiB) *before* aligning `offset` up and `end` down to 1 MiB boundaries (`lines 476-479`). If a gap is e.g. 16 MiB unaligned or has `end <= aligned`, `card->size` becomes `0` (or `< kSmallestFreeSpace`) and the card is still added to `disk->partitions`.
- **Scenario:** A disk has a small unaligned gap between partitions; screen `n2b` displays an unselectable `"Free space · 0 KB"` card.
- **Rule / spec broken:** Clean partition card list (`docs/design/INSTALLER.md`, P9).
- **Fix:** Compute `aligned` and `end` first, and skip the gap if `end <= aligned || end - aligned < kSmallestFreeSpace`.

---

### 20. [Low] `BNote::Draw()` decodes `dialog-error` from disk on every repaint

- **Where:** `distro/ui/Note.cpp:192-207`
- **What is wrong:** When `Kind() == B_NOTE_ERROR`, `BNote::Draw()` constructs a stack `BBitmap` and calls `BIconUtils::GetSystemIcon("dialog-error", &icon)` inside `Draw()` on every expose/resize/redraw.
- **Scenario:** Moving a window across the failure screen (`n5e`) repeatedly opens and decodes the system icon HVIF on every paint event.
- **Rule / spec broken:** Standard Haiku `BView::Draw()` hygiene and `docs/LIBR5.md` sharp-icon caching pattern.
- **Fix:** Cache the rendered icon bitmap (or render on `SetKind()` / `B_FONTS_UPDATED`) rather than inside `Draw()`.

---

### 21. [Low] `InstallHeader` and `InstallWindow` bake colors/fonts at construction and ignore `B_FONTS_UPDATED` / `B_COLORS_UPDATED`

- **Where:** `distro/rest/src/apps/installer/InstallViews.cpp:223-228` (`InstallHeader`), `distro/rest/src/apps/installer/InstallWindow.cpp:94-116` (`small_text`, `form_label`), `352-357` (`fPartitionDisk`)
- **What is wrong:** `InstallHeader::MessageReceived()` handles `B_COLORS_UPDATED` but not `B_FONTS_UPDATED`, so `fPebble` is never re-rendered when the font size changes. `small_text()`, `form_label()`, and `fPartitionDisk` call `SetHighColor(mix_color(ui_color(...)))` once at construction time, so they do not update when switching between Light and Dark themes.
- **Scenario:** The person switches theme or font size in Appearance/Settings while running Installer from Try R5; text labels keep the old light/dark contrast and the header pebble stays at the old pixel size.
- **Rule / spec broken:** `docs/LIBR5.md:71` ("re-render the bitmap on `B_FONTS_UPDATED`") and `docs/design/INSTALLER.md` section 4 ("follow light and dark themes").
- **Fix:** Handle `B_FONTS_UPDATED` in `InstallHeader` (calling `_UpdatePebble()`, `InvalidateLayout()`, `Invalidate()`), and update label colors on `B_COLORS_UPDATED` (or use `SetHighUIColor()` where applicable).

---

### 22. [Low] `InstallLog` writes to `/boot/system/cache/tmp/r5-installer.log` without handling non-root permission errors

- **Where:** `distro/rest/src/apps/installer/InstallLog.cpp:24`, `39-40`, `68-75`
- **What is wrong:** `install_log()` appends to `/boot/system/cache/tmp/r5-installer.log`. If Installer runs as a non-root user and `/boot/system/cache/tmp` is not writable by that user (or an earlier root run created `r5-installer.log` owned by root with mode `0644`), `fopen(kLogPath, "a")` silently fails, and clicking "Save log" on `n5e` then fails with `B_ENTRY_NOT_FOUND` or saves a stale log from a previous run.
- **Scenario:** A standard user runs Installer from Try R5, hits an error, and clicks "Save log" — the alert reports `"The log could not be saved: No such file or directory"` (or saves an old log).
- **Rule / spec broken:** Failure path ("Save log" works reliably).
- **Fix:** Fall back to `B_USER_CACHE_DIRECTORY` or `/tmp` (or create a per-run file in `/tmp` with a fallback path) if `/boot/system/cache/tmp/r5-installer.log` cannot be opened for append.

---

## Fine as it is

The following areas were checked and look solid:

- **Administrator prompt ordering and "No" path:** `WorkerThread::_PerformR5Install()` (`WorkerThread.cpp:1757-1766`) runs `BAdminKit::BAdminRequest::Go()` before any disk preparation; answering "No" returns `B_CANCELED` with `diskChanged = false`, and `InstallWindow::_InstallStopped()` (`InstallWindow.cpp:1365-1370`) returns cleanly to "Check and install" with no side effects.
- **No passwords in logs or argv:** Checked `InstallLog.cpp`, `InstallWindow.cpp`, `WorkerThread.cpp`, and `SudoServer.cpp`. The password is never logged to `install_log()`, `syslog()`, or `stderr`, and never passed in process `argv`. `SudoServer.cpp:922-924` properly wipes its local `BString password` with `BSecurityKit::BSecureBuffer::WipeMemory()`.
- **Account rename and first-boot uid migration:** `SudoServer.cpp:646-771` renames the `/boot/home` account in `passwd`, updates group memberships in `group`, writes an Argon2id hash in `shadow` (mode `0600`, `0:0`, atomic rename), and writes `shadow` before `passwd`. Verified against `distro/login/LoginApp.cpp:933` and `distro/users/AccountAdmin.cpp:1356-1364`: `migrate_admin_off_root()` runs on sign-in even when a password is already set, and finds the account by `/boot/home` (`find_first_home_admin`), so the renamed account migrates cleanly off uid 0 on first boot.
- **Screen order, texts, and footer buttons (`n0`–`n6`, `n4a`, `n5e`):** Every screen title, subtitle, step line (`1 How › 2 Disk › 3 Account › 4 Check › 5 Install`, hidden with preserved height on `n0` matching `installer.html:421`, all 5 done on `n6`), card text (T1–T16, P1–P21), disk preselection (only when 1 usable disk, per section 15), Windows card visibility (only when Windows is found, per section 15), backup tick gating "Install", Cancel as default on `n4` and `n4a`, and consent tick gating red "Erase and install" match the mockup and section 15. (Glass panel and pill are explicitly deferred to step 2 in `docs/design/INSTALLER.md` section 6.)
- **GPT/FAT32/BFS constants and keymap attribute:** Verified against Haiku's `gpt_known_guids.h` (`"EFI system data"`, `"Be File System"`, `"Microsoft Reserved"`, `"Microsoft Recovery"`, `"Windows data"`, `"BIOS boot data"`), `mkdos.cpp` (`"fat 32"`), and `Keymap.cpp` (`"keymap:name"`).
- **ABI discipline in `libr5ui`:** `BAccentButton::SetDestructive()` / `IsDestructive()` and `BNote::SetKind()` / `Kind()` are non-virtual additions at the end using `_reserved[0]`, without changing class size or vtable layout. `BChoiceCard` follows the `BRadioButton` / `BControl` shape with `Data* fData`, `_ReservedChoiceCard1`–`4`, `uint32 _reserved[4]`, `Archive()` / `Instantiate()`, and `scripts/apply-r5ui.py` installs `ChoiceCard.h` and `ChoiceCard.cpp` into both image profiles.
- **Licensing and SPDX headers:** All new R5 C++ files carry `SPDX-FileCopyrightText: 2026 R5 Operating System Contributors` and `SPDX-License-Identifier: MIT`; modified Haiku files keep their original copyright/MIT headers with R5 changes wrapped in `SPDX-SnippetBegin`/`SPDX-SnippetEnd`; `r5_pebble.inc` keeps `GPL-3.0-or-later` matching `AGENTS.md`.
- **`CHANGELOG.md`:** Honest about scope, limits, and "not built, not booted yet" status, with no invented test results.
