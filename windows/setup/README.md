<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# R5 Setup for Windows

A Windows program that installs R5 next to Windows on its own partitions. Design: `docs/design/WINDOWS-SETUP.md`; screens: `docs/design/windows-setup-mockup/`.

It is built only on GitHub Actions (`.github/workflows/windows-setup.yml`), with MinGW-w64 GCC from MSYS2. Nothing needs to be installed on a developer's PC.

## Step 1: BFS on Windows

`bfs/` runs Haiku's own BFS add-on inside Haiku's `fs_shell` on Windows, as the Haiku build already does on Linux to make R5's images. No Haiku file is changed:

- `win_compat.h` is included first in every Haiku file and gives MinGW the POSIX pieces Windows lacks.
- `win_host.cpp` is the host layer that Haiku's `libroot_build` is on Linux (`_kernbuild_open()`, positional reads and writes, `stat` with a real file identity), written with the Windows API.
- `fssh_hash.cpp` and `fssh_block_cache.cpp` are copies of two `fs_shell` files that keep a pointer in a `long`. On Windows a `long` is 32 bits, so a pointer above 4 GB lost its upper half. The R5 change in each is marked with SPDX snippets; the Haiku files are unchanged.
- `win_disk.cpp` opens a physical disk (`\\.\PhysicalDriveN`) only for a window that was named first: the R5 partition. Every read and write is checked against it before Windows sees it, and done in whole sectors. `fs_shell`'s own file restriction moves offsets into a partition but does not cut a write that runs past its end, so this check is the one that counts.
- `bfs_check.cpp` runs BFS's own check (the ioctls of `bfs_shell`'s `checkfs`) on a mounted volume without fixing anything.
- `r5_bfs_copy.cpp` is a test tool: it mounts the BFS volume of an R5 image and a new BFS volume at the same time, copies the first into the second with `fs_shell`'s own copier (attributes included), puts back owner, mode and times, and compares every directory, file, link and attribute.

```
r5-bfs-copy <R5 image> <new image> <size in MiB>
r5-bfs-copy <R5 image> \\.\PhysicalDriveN <offset> <size>
```

After the copy the new volume is mounted again read-only, so the comparison and the check read what is on the disk. The workflow runs both forms on the newest R5 release; the second on a virtual disk with an NTFS volume before and after the R5 partition, which must come out unchanged.

## Step 3: disk space for R5

`storage/` asks Windows itself to free up disk space, through the Storage Management API (WMI, `root\Microsoft\Windows\Storage`), which is what Disk Management and PowerShell's `Resize-Partition` use. R5 Setup never resizes NTFS on its own.

- `StorageSession` finds a volume's partition and disk, asks how small Windows can make it (`GetSupportedSize`), shrinks it (`Resize`), makes partitions with a GPT type (`MSFT_Disk.CreatePartition`) and deletes them (`DeleteObject`).
- `r5_room.cpp` places R5's partition and the 6 GB recovery partition after the Windows volume. It follows the installer's rules from `distro/installcore/R5InstallLayout.h`: 1 MiB boundaries, recovery at the end of the space, and free space already there used first. Before each change it writes a journal. `undo` deletes only partitions of R5's two types at the journal's offsets, then gives Windows its old size. A failed `make` undoes at once.

```
r5-room plan <drive letter> <R5 size in MiB>
r5-room make <drive letter> <R5 size in MiB> <journal file>
r5-room undo <journal file>
```

## Step 4: the install itself

`r5-bfs-copy --install <login> "<real name>"` does what the installer does to R5's partition. The password is read from standard input, never from the command line.

- **Copy:** entry by entry, following the installer's rules (`distro/installcore/R5CopyRules.h`, the installer's `EntryFilter`). The live medium's marker, the Try R5 session, the logs and the live session's home files stay behind. The shadow file is written with every empty password locked.
- **Indices:** the installer's six default indices, plus every index of the medium.
- **Account:** `R5InstallAccount.h` edits `passwd`, `group` and `shadow` the way `sudo_server` does it for the installer. The image's `user` gets the chosen login and name, and the people made on the medium are dropped. The password hash is Argon2id with R5's parameters, through the same Monocypher (`R5InstallHash.h`); the salt comes from `BCryptGenRandom`. Then `home/users/user` becomes `home/users/<login>`.
- **Finish:** `system/packages/administrative/FirstBootProcessingNeeded`, as `_LaunchFinishScript()` writes it.
- **Check:** the comparison expects exactly these differences and nothing else, then checks the account line, that the password matches its hash, the home folder and the finish file.

The installer, `sudo_server` and `BPasswordHash` still have their own copies of these rules. #5502 moves them onto `distro/installcore`.

## Step 5: the loader and the start entry

`boot/r5_start.cpp` (`r5-start`) does steps 7 and 8 of the design.

```
r5-start loader <R5 image> <drive letter> <journal>
r5-start entry <drive letter> <journal> [--variables <folder>]
r5-start undo <journal> [--variables <folder>]
r5-start firmware
```

- **Loader:** it comes from the image's own EFI partition: the FAT partition of the anyboot image (MBR type `0xef`), `EFI\BOOT\BOOTX64.EFI`. It goes to `EFI\R5\R5X64.EFI` on the EFI system partition of Windows' disk. It is written under a temporary name, then renamed and read back. When the EFI partition holds another system's start files (anything but Microsoft, BOOT, R5 or a maker's tools), R5 Setup stops, as the installer does. `EFI\BOOT` and `EFI\Microsoft` are not touched.
- **Start entry:** the hard drive node is read from the disk's own GPT, with the primary table first and the backup if the primary fails its CRCs. The load option, the free number and the new order (R5 first, everything else as it was) come from `distro/installcore/R5EfiBoot.h`, the same bytes as `sudo_server`'s `EfiBootEntry.cpp`. Boot####, BootOrder and BootNext are written with `SetFirmwareEnvironmentVariableExW` and each one is read back. A failed write puts the old values back.
- **Undo:** BootNext only when it still points at R5, BootOrder as it was, the entry deleted, and the loader and the `EFI\R5` folder removed.
- **`--variables`:** keeps the variables as files in a folder instead of the firmware, for the test.
- **`firmware`:** only reads BootOrder.

## Step 6: the recovery partition

`r5-bfs-copy --recovery <source> \\.\PhysicalDriveN <offset> <size>` does what the installer's `_SetUpRecovery()` does.

- **Volume:** a BFS volume named "R5 Recovery".
- **System:** the same system as R5, copied with the same rules.
- **Accounts:** back to the image's own. The people made on the medium are dropped, and the image's account has an empty password again, so R5 asks for one at the first sign-in after Erase (`r5_install_reset_recovery_accounts()` in `R5InstallAccount.h`).
- **Network services:** `system/settings/network/services` starts nothing; the installed file is kept as `services.r5-installed`.
- **Marker:** `system/settings/r5-recovery`, which makes this partition start Recovery instead of Sign in.

The comparison expects exactly those differences and reads them back.

## Step 7: location, keyboard and language

- **`r5-locale`** (`locale/r5_locale.cpp`) reads three things from Windows and only reads:
  - the time zone, turned into an IANA zone with Windows' own ICU (`ucal_getTimeZoneIDForWindowsID()`, Windows 10 1903 and later);
  - the keyboard layout, turned into an R5 keymap with the table in `distro/installcore/R5SetupChoices.cpp`. Unknown, Dutch and Cyrillic layouts become US-International, as in the installer;
  - the display language, as a Locale Kit language (`nl_NL`).
- **`r5-bfs-copy --install <login> <name> --location <time zone> <keymap> <language>`:**
  - writes `RTC_time_settings` (`local`) for root and for the person, as `_SetClock()` does;
  - writes the choices to `system/settings/r5-setup-choices` (root's, 0600).
- **Why the first start finishes the job:** `Locale settings`, `Time settings` and `Key_map` are BMessages or come from the system package, which R5 Setup cannot write on Windows. On the first start, FirstBootPrompt's silent path for an installed system takes over:
  - it applies the choices with the Locale Kit and the Keymap code;
  - it copies the three files into the person's settings;
  - it removes the choices file.

## Step 8: the checks before anything is written

`r5-check <drive letter> <bytes the medium uses>` (`check/r5_check.cpp`) runs the checks of the design's section 2. It only reads and prints one line per check: `CHECK <name> ok|ask|stop <text>`. It exits 1 when one stops.

| Check | How it is read |
|---|---|
| `uefi` | `GetFirmwareType()` and `IsWow64Process2()` |
| `disk` | GPT, not USB, one EFI system partition with 8 MB free |
| `bitlocker` | `Win32_EncryptableVolume` for every volume on that disk; a decryption in progress shows its percentage |
| `secureboot` | the `SecureBoot` variable |
| `faststartup` | `HiberbootEnabled`; it only asks |
| `health` | `MSFT_Disk.HealthStatus` and `MSFT_Volume.Repair` with Scan |
| `space` | the most Windows can give (`r5_room_most()`) against the installer's minimum (`r5_install_minimum_next_to_windows()`) |
| `power` | the charger; it only asks |
| `update` | `RebootRequired` |

`r5-bfs-copy --used <image>` gives the bytes the medium uses. `storage/RoomSpace` (the space after Windows and the EFI partition search) and `boot/Firmware` are shared with `r5-room` and `r5-start`.

## Step 9: the journal and RunOnce

`state/SetupState` is step 3 of the design's section 5. Neither file nor entry ever holds a password.

- **The folder:** `%ProgramData%\R5 Setup`. It is made owned by the administrators, with rights for SYSTEM and the administrators only, not inherited. A folder an earlier R5 Setup left is used again, with those rights set again; a folder owned by anyone else is refused and never read.
- **What it holds:**
  - `state`: the step reached, written under a temporary name and moved over the old one;
  - the journals of `r5-room` and `r5-start`, written the same way. They name the disk and the Windows volume by their GUIDs, because Windows can number the disks differently at the next start;
  - a copy of `R5Setup.exe`, the one `RunOnce` starts: the program itself is often in Downloads, where any program of that person can replace it;
  - `download`, which stays after an undo until R5 Setup closes, so that Try again goes on with it.
- **RunOnce:** while the journal exists, an `HKLM` `RunOnce` entry starts R5 Setup at the next sign-in. Windows removes such an entry before running it, so R5 Setup puts it back (`KeepResume()`) when it starts from it and the journal is still there.
- **When done:** `Finish()` removes the journal, the folder and the entry.

`r5-state begin <program> <arguments> | step <n> | show | resume | done` does the calls on their own, for the test.

## Step 10: uninstall

R5 Setup takes R5 off the PC again from Installed apps (the design's section 7).

- **The entry in Installed apps:** `state/UninstallEntry` copies `R5Setup.exe` to `%ProgramFiles%\R5 Setup` and writes the key `HKLM\...\Uninstall\R5OperatingSystem` with the name, the publisher, the size and the command `R5Setup.exe --uninstall`.
- **The start entry and the loader:** `r5-start remove <Windows letter>` finds the EFI partition on Windows' disk and removes every firmware entry that points at `EFI\R5`, takes them out of `BootOrder` and `BootNext`, deletes `R5BootMenu`, and then the files in `EFI\R5` and the folder. Windows' entries and `EFI\Microsoft` stay.
- **The partitions:** `r5-room remove <Windows letter>` removes each R5 partition that sits right before an R5 Recovery partition on Windows' disk, Recovery first. Both are found by their type GUIDs; the storage API gives no GPT names, and the R5 Recovery type is R5's own. When the pair came right after Windows, Windows grows back over the space; otherwise the space stays free.
- **Last:** `r5-state unregister` removes the key, the copy in Program Files and the folder (at the next restart if the program is still running).

`r5-state register <exe> <bytes>` and `r5-state unregister` do the entry on their own, for the test.

## The program: R5Setup.exe

`R5Setup.exe` is the program people start (design sections 8 and 9). It is one file: every tool above is linked into it, and `R5Setup.exe --tool <name> ...` runs one (`app/Tools.cpp`). The window starts each step as a child process of itself and reads its lines.

- **The window** (`app/SetupWindow`): R5's yellow tab and a square panel without Windows' frame, R5's shadow in a second window under it, Direct2D and DirectWrite, the pebble PNGs from the brand kit drawn 1:1. Buttons, fields and the disk space slider are real Windows controls, so the keyboard, the clipboard and screen readers work. Colours and sizes are the approved mockup's (`app/Theme.h`).
- **The steps** (`app/SetupFlow`): the checks (`release`, `check`, `locale`), then the install in the order of the design: journal, download, room, R5, Recovery, loader, start entry, Installed apps. A failure or Stop puts everything back from the journal. `--resume` (RunOnce) offers Undo or Try again; `--uninstall` (Installed apps) uninstalls R5 after a red confirmation. The window's words follow Windows and macOS: disk space, startup menu, uninstall.
- **The download** (`download/`, tool `download`): the newest release is found through GitHub's `releases/latest` redirect (no API, no rate limit). `r5-os-anyboot-x86_64.iso.xz`, `SHA256SUMS` and `SHA256SUMS.sig` go into `%ProgramData%\R5 Setup\download` with resume. The signature is checked with the R5 release key (`distro/release/r5-release-key.pem`, Ed25519 through Monocypher), then the hash, then the xz is unpacked with XZ Embedded (0BSD) and the image's hash checked again. "I already have the file" takes an `.iso.xz` or `.iso` with its `SHA256SUMS` and `.sig` beside it.
- **Screen shots:** `R5Setup.exe --screenshot <screen> <file.png>` draws one screen with made-up values and no step running; the build saves all of them as the artifact `r5-setup-screens`.
