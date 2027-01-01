# R5 Setup for Windows: design

Design, 14 Dec 2026, issue [#5495](https://github.com/r5-operating-system/r5os/issues/5495). The owner approved this document's choices (section 0) and the mockup of section 9 that day. **Built:** the program came in [#6436](https://github.com/r5-operating-system/r5os/pull/6436) (29 Dec 2026, `windows/setup`); its first version was [#5501](https://github.com/r5-operating-system/r5os/pull/5501), which was closed. Sections 5, 7 and 9 were brought up to date with it on 29 Dec 2026: when an install counts as finished, an uninstall that stops, the program's copies and the Fast Startup texts.

R5 Setup for Windows is a normal Windows program that installs R5 next to Windows on a real partition. It does the preparation people now do by hand before they use the installer on a stick (#5472): turn off Fast Startup, make room, write R5, add the start entry. The stick installer stays; this is a second way in.

It is not BeOS 5 Personal Edition or Ubuntu's Wubi. Both put the other system in a file on C:. Wubi was dropped because those installs broke when Windows moved, defragmented or checked that file. R5 Setup writes R5 onto its own partitions, so after the install Windows and R5 do not share anything but the EFI system partition, exactly as after the stick installer.

## 0. The owner's choices (14 Dec 2026)

| # | Topic | Choice |
|---|---|---|
| S1 | How R5 gets onto the partition | **Everything from Windows.** The program writes the BFS file systems itself, with Haiku's own BFS code built for Windows (section 4). One restart, straight into the installed R5 |
| S2 | What starts after the install | **The same as the stick.** R5's entry first in the firmware's boot order, R5's menu at every start, Windows by default after 10 seconds (`docs/design/INSTALLER.md`, section 18) |
| S3 | BitLocker or device encryption on | **Turn it off first.** The program stops, explains how to turn it off in Windows, and can be started again once Windows has finished decrypting |
| S4 | Secure Boot on | **Explain only.** The program says that R5 needs Secure Boot off today and how to do it, and stops. Started again with Secure Boot off, it continues |
| S5 | Code signing | **SignPath Foundation** (free for open-source projects; the publisher Windows shows is "SignPath Foundation") |
| S6 | The account | **In the Windows program**, as on the stick: your name, username, password. The program writes the account onto the R5 disk |
| S7 | Language and toolchain | **C++ and Win32**, one `.exe`, built and signed on GitHub Actions on a Windows runner |
| S8 | The pebble | **The generator's PNGs**, at the size shown, never scaled; the program's `.ico` from the same generator. An exception to "Every program draws it with `r5_pebble_bitmap()`", which a Windows program cannot call (section 9) |
| S9 | Uninstall | **In Windows' Installed apps** (Settings › Apps › Installed apps), "R5 Operating System", with a red confirmation |
| S10 | Location and keyboard | **Taken from Windows** (time zone, keyboard, language) and shown on the overview with Change; no screen of their own |
| S11 | Fast Startup | **Asked, then turned off by the program.** Hibernation itself stays |
| S12 | An image you already have | **Yes, as the second choice.** Download is the default; "I already have the file" picks the same `.iso` people use for a stick. Both go through the same signature and hash check |
| S13 | Where the code lives | **In r5os, in its own folder** (`windows/setup/`, D2), not a separate repository (owner, 14 Dec 2026) |

Decided by this design (no owner question; the owner can change any of them in the review):

| # | Topic | Choice |
|---|---|---|
| D1 | Wi-Fi | Not carried over from Windows in the first version: Windows only gives a saved password back in plain text (`netsh wlan export profile key=clear`), and R5 stores it in plain text too (`docs/VPN-KIT.md`). R5 asks for Wi-Fi after the first start |
| D2 | Where the source lives | `windows/setup/` at the top of the repository: not under `distro/`, which is copied into the Haiku tree. The code shared with the R5 installer lives in `distro/installcore/` (section 8) |
| D3 | Texts | English first, written for the mockup and approved by the owner with it; translations later through the same Weblate project as R5 (issue to open with the code) |
| D4 | CPU | x86-64 Windows only. On Windows for ARM the program says R5 is not ready for this PC yet and stops |

## 1. The result on the disk: the same as the stick

R5 Setup makes exactly the result of the stick installer's "Install next to Windows" (`docs/design/INSTALLER.md`, sections 16 and 18; `WorkerThread::_CreateR5AndRecovery()`). There is no second layout.

| Piece | Value | Source in the installer |
|---|---|---|
| R5 partition | GPT type BFS (`42465331-3BA3-10F1-802A-4861696B7521`), volume name "R5", BFS with `block_size 2048`, starts and ends on 1 MiB | `kPartitionTypeBFS`, `kR5VolumeName`, `kR5BFSParameters` (`WorkerThread.cpp:703`), `install_align_up()` / `install_align_down()` |
| R5 Recovery partition | GPT type `4C7718A1-CCBB-4D23-844E-96B814CDDDDA`, volume name "R5 Recovery", 6 GB, at the end of the space | `R5RecoveryPartition.h`, `install_room_next_to_recovery()`, `_SetUpRecovery()` |
| Loader | `EFI/R5/R5X64.EFI` on Windows' EFI system partition; `EFI/Microsoft` and `EFI/BOOT/BOOTX64.EFI` never touched | `_WriteLoaderTo()`, section 18 |
| Start entry | `Boot####` "R5 Operating System", hard-drive node (GPT signature) + `\EFI\R5\R5X64.EFI`, active, first in `BootOrder`, Windows' entry kept, `BootNext` once | `distro/sudo/EfiBootEntry.cpp`, `r5_efi_add_boot_entry()` |
| Boot menu | `R5BootMenu` not written: missing means Windows after 10 seconds, the stick's default | `<drivers/r5_boot_menu.h>`, section 18 |
| Hardware clock | Local time (next to Windows) | `WorkerThread::_SetClock()`, section 17 |
| Contents of R5 | The medium's system, copied with the installer's rules; the account; location, keyboard and language; `FirstBootProcessingNeeded` | `_CopySystem()` with `EntryFilter`, `kMsgSudoInstallAccount`, `_SetClock()`, `_LaunchFinishScript()` |
| Contents of Recovery | The same system with the recovery rules: image accounts, the no-services `services` file, the `r5-recovery` marker | `_SetUpRecovery()` with `kCopyRecovery` |

How the two stay the same is section 8: every rule above moves into one small portable library that both programs compile, so a later change to the layout changes both.

## 2. The checks before anything is written

All checks only read. The program runs as administrator (its manifest asks for it once at start, with Windows' own prompt).

| Check | How (Windows API) | When it fails |
|---|---|---|
| 64-bit UEFI | `GetFirmwareType()` is `FirmwareTypeUefi`; `IsWow64Process2()` gives the native machine `IMAGE_FILE_MACHINE_AMD64` (64-bit Windows on UEFI starts from 64-bit firmware) | "R5 needs a PC that starts with UEFI." A BIOS (legacy) start or Windows for ARM stops here (D4) |
| Windows' disk | The disk of the Windows volume (`MSFT_Partition` of `C:` in the Storage Management API, `root\Microsoft\Windows\Storage`): GPT, internal (bus type not USB), an EFI system partition on the same disk with at least 8 MB free (R5's loader is a few MB) | Stops with one plain sentence; R5 Setup never uses another disk |
| BitLocker and device encryption | `Win32_EncryptableVolume` (`root\CIMV2\Security\MicrosoftVolumeEncryption`): `ProtectionStatus` and `ConversionStatus` of every volume on that disk. Device encryption is the same class | S3: stops and explains: Settings › Privacy & security › Device encryption, or Control Panel › BitLocker Drive Encryption › Turn off BitLocker; decrypting may take an hour or more, keep the PC on the charger; start R5 Setup again afterwards. While decryption runs, the check screen says "Windows is still decrypting (63 %)" |
| Secure Boot | `GetFirmwareEnvironmentVariableExW(L"SecureBoot", EFI global GUID)` is 1 (the same as `Confirm-SecureBootUEFI`) | S4: stops and explains (section 9, screen 2): "R5 can't start while Secure Boot is on. Restart your PC, open its firmware settings (often F2, F10 or Del while it starts) and turn Secure Boot off. Then start R5 Setup again." Plus: "Windows keeps working with Secure Boot off." The program does not restart into the firmware itself (owner: explain only) |
| Fast Startup | `HiberbootEnabled` under `HKLM\SYSTEM\CurrentControlSet\Control\Session Manager\Power` | S11: asked on the check screen ("Turn off Fast Startup"); the program writes 0, which is what the Control Panel tick does. Hibernation stays available |
| Disk health | `MSFT_PhysicalDisk.HealthStatus` is Healthy; `MSFT_Volume.Repair` with `-Scan` on `C:` (Windows' online chkdsk) reports no errors | Stops: "Windows reports a problem with this disk. Back up your files and let Windows repair it first." |
| Free space | `MSFT_Partition.GetSupportedSize()` of `C:` gives `SizeMin`, the smallest Windows can shrink to (it already counts files Windows cannot move) | The slider range of section 3. Too little: "Windows can give R5 at most 12 GB; R5 needs 17 GB." with the two usual reasons (files Windows cannot move, a nearly full disk) |
| Power | `GetSystemPowerStatus()`: on the charger | Asked, not blocking: "Connect the charger. Writing R5 takes about 15 minutes." |
| Pending Windows update | `HKLM\...\WindowsUpdate\Auto Update\RebootRequired` exists | Asks to restart Windows first: an update during the next restart may move partitions or reset the boot order |

R5 needs, with the stick's rule (`install_erased_disk_needed()` without the EFI partition, which Windows already has): what the medium uses plus a fifth (at least 4 GB) for R5, plus 6 GB for Recovery, plus the 1 MiB boundaries. Windows keeps what it uses plus 20 GB; R5 Setup suggests 64 GB for R5 (23 Nov 2026, `INSTALLER.md` section 2).

## 3. Making room: Windows shrinks its own volume

R5 Setup never resizes NTFS itself. Windows shrinks `C:` with the same code Disk Management uses.

- **API:** the Storage Management API (WMI, `root\Microsoft\Windows\Storage`): `MSFT_Partition.GetSupportedSize()`, then `MSFT_Partition.Resize(newSize)`. This is what PowerShell's `Resize-Partition` calls, and since Windows 8 the supported layer over the older Virtual Disk Service. Not `diskpart` scripts: their output is text meant for people, translated per language.
- **Order:** the online scan of section 2 first; then `Resize`; then the two new partitions with `MSFT_Disk.CreatePartition(Offset, Size, GptType)`, R5 first and Recovery at the end, both aligned to 1 MiB with the numbers of the shared library (section 8). Windows gives partitions with a type it does not know no drive letter and does not mount them.
- **Unmovable files:** `SizeMin` already stops before the page file, the hibernation file, restore points and the MFT. R5 Setup does not delete or move them. When the room is too small, it says how much more Windows could give after the person turns off hibernation or deletes old restore points, and leaves that to them.
- **Free space already there:** when the disk already has free space after `C:` (someone shrank it before), it is used first and `C:` is only shrunk for the rest.

## 4. Getting R5

| Topic | Design |
|---|---|
| What is downloaded | The release's own files on GitHub Releases: `r5-os-anyboot-x86_64.iso.xz`, `SHA256SUMS` and `SHA256SUMS.sig` (`scripts/publish-release.py`). No second download format: the same file people write to a stick |
| Which release | The newest release that is not a pre-release, from the GitHub API (`/repos/r5-operating-system/r5os/releases/latest`); its name and build are shown on the download screen |
| Check | `SHA256SUMS.sig` is checked with the R5 release key (Ed25519, `distro/release/r5-release-key.pem`, built into the program) using Monocypher, which R5 already ships (`distro/security/monocypher`). Then the SHA-256 of the `.xz` and, after unpacking, of the image (Windows CNG, `BCryptHash`). A file that fails is deleted and never written to a disk |
| Resume | WinHTTP with HTTP `Range` requests into `%ProgramData%\R5 Setup\download\`; a stopped download (sleep, lost Wi-Fi, a restart for the Secure Boot step) continues where it stopped. The partial file is checked only when complete |
| Unpack | XZ Embedded (0BSD, the small decoder of the xz project) unpacks the `.xz` while it is read, into the image file next to it |
| Offline (S12) | "I already have the file", on the overview and on the check screen when GitHub can't be reached; "Download R5 instead" goes back. Picks an `.iso` or `.iso.xz`. R5 Setup still wants `SHA256SUMS` and `SHA256SUMS.sig` next to it and checks them the same way; without them it says so and does not continue |
| When | Downloading happens after the checks and before anything on the disk changes, so a failed download changes nothing |

## 5. Writing R5 from Windows (S1)

### How a Windows program writes BFS

Haiku already writes BFS on a computer that is not Haiku: the build makes R5's images on Linux with `bfs_shell` (`haiku/src/tools/bfs_shell`), which is Haiku's real BFS add-on compiled against `fs_shell` (`haiku/src/tools/fs_shell`, 58 files), a small layer that gives the add-on a VFS, a block cache and a device on top of the host. Both are MIT. R5 Setup uses the same code, built for Windows:

- **New:** a Windows back end of `fs_shell` (files, threads, locks, time), and a device that is a window of the physical disk: `\\.\PhysicalDriveN` opened as administrator, from the partition's first byte to its last, reads and writes in whole sectors with aligned buffers (`FILE_FLAG_NO_BUFFERING`). Windows lets an administrator write sectors that belong to no mounted volume; it refuses writes inside a mounted volume (Microsoft, "Blocking direct write operations to volumes and disks", Windows Vista and later). The R5 partitions have a type Windows does not mount, so this works and cannot touch `C:` by mistake: the device refuses any offset outside the partition before Windows sees it.
- **Two volumes at once:** the image's BFS volume (read-only, from the downloaded file) and the new R5 volume. `fs_shell`'s VFS is a copy of the kernel's and already keeps a table of mounts (`sMountsTable` in `haiku/src/tools/fs_shell/vfs.cpp`; it mounts `rootfs` at `/` and the volume at `/myfs`). The one-volume limit is only in the shell around it (`fssh.cpp`, one fixed mount point `kMountPoint`). R5 Setup does not use that shell: it calls the VFS itself, mounts the image at one path and the new partition at another, and copies between them with attributes. No own BFS tool is needed. Proven by the first code step (PR #5501, 14 Dec 2026): on GitHub's Windows runner the BFS add-on mounts the release image's volume and a new one at the same time, and `fs_shell`'s `command_cp` copies one into the other with attributes, 0 differences. The same Windows port is what `bfs_fuse` on Windows needs (parked plan of 13 Nov 2026), so it is built once for both.
- **Initialize:** BFS with `block_size 2048` and the name "R5", as `r5_initialize_partition()` does.
- **Copy:** the files of the image's BFS volume with the installer's copy rules (`EntryFilter`, `kCopyErase`), attributes included. The image is the live medium; the rules drop what makes it a live medium (`system/settings/r5-live-medium` and the rest of the filter), as the installer does.
- **Finish:** what `_LaunchFinishScript()` does: `system/cache/tmp`, `system/packages/administrative`, `FirstBootProcessingNeeded`.
- **Account (S6):** the `user` account of the image is renamed to the chosen username, its home `home/users/user` to `home/users/<username>`, and `passwd`, `group` and `shadow` are written with the real name and the Argon2id hash: what `sudo_server`'s `kMsgSudoInstallAccount` and `rename_image_home()` do. The hash is made with the same function and parameters as `make_password_hash()` (`distro/security/PasswordHash.cpp`, Monocypher's Argon2id). The password lives only in memory, is cleared with `SecureZeroMemory()` after hashing, and is never written to a log, a file or the command line.
- **Location, keyboard, language (S10):** Windows' time zone becomes an IANA zone through Windows' own ICU (`ucal_getTimeZoneIDForWindowsID()`, Windows 10 1903 and later); the keyboard layout (KLID) becomes an R5 keymap through a short table in the shared library (unknown layouts: US-International, the installer's fallback); the display language becomes the Locale Kit's language. They are written as `_SetClock()` and the carried settings do: `Time settings`, `RTC_time_settings` (local), `Locale settings`, `Key_map`.
- **Recovery:** the second partition is initialized and filled the way `_SetUpRecovery()` does: the same system with `kCopyRecovery`, the image accounts put back, the `services` file that starts nothing (the installed one kept as `services.r5-installed`), the `r5-recovery` marker.

### Order, and what happens when it stops halfway

Nothing that decides how the PC starts changes before R5 is completely on the disk. The order:

| Step | What changes | If it stops here |
|---|---|---|
| 1. Checks, questions, download, signature | Nothing on the disk (only the download folder) | Nothing to undo |
| 2. Fast Startup off | One registry value | Stays off; harmless |
| 3. Journal | `%ProgramData%\R5 Setup\state` (which step, the partitions' GUIDs and offsets, never a password) and a `RunOnce` entry that starts R5 Setup at the next sign-in | — |
| 4. Shrink `C:` | Windows' own resize | Free space after `C:`; the undo gives it back |
| 5. Create R5 and Recovery | Two partitions Windows does not mount | Undo deletes them |
| 6. Write R5, write Recovery | Only inside the two partitions | Undo deletes them |
| 7. Loader to `EFI/R5/R5X64.EFI` | One folder on the EFI partition, written to a temporary name and renamed when complete | Undo deletes the folder |
| 8. Start entry, `BootNext` | `Boot####`, `BootOrder`, `BootNext` | Last step; the old `BootOrder` is in the journal |
| 9. Done | The journal says "done" first. Then the uninstall entry is added (section 7), and the journal and `RunOnce` are removed | R5 is installed. The next start of R5 Setup does the rest; there is no undo |

- **A failure the program sees** (a write error, a full disk, a cancel): it undoes at once, from the last step back, and shows what happened and that Windows and its files were not changed. The undo is the uninstall of section 7 limited to what the journal says was made.
- **A power cut or a crash:** Windows starts as before, because the start entry is only written in step 8. At the next sign-in `RunOnce` starts R5 Setup, which reads the journal and offers "Undo" (default) or "Try again", unless the install had finished (next point). A half-written R5 partition is never started: no entry points at it.
- **A finished install is never undone.** From "done" in the journal on, R5 is installed, also when the power goes before the uninstall entry is there or the journal cannot be deleted. At the next start R5 Setup finishes that work and shows the "installed" screen, without a countdown. It does the same when the journal still says step 8 but the firmware already has R5's entry: that entry is written last, so the loader and both partitions are there too. Without the entry it is an install that stopped, with Undo and Try again. An undo first puts the journal back to step 7, so an undo that stops halfway is not taken for a finished install. To remove a finished R5 there is only the uninstall of section 7.
- **Back to a working Windows:** at every step before 8 the PC starts Windows as it did. After step 8, R5's menu starts Windows after 10 seconds anyway; if R5's loader cannot run (Secure Boot turned on again later), the firmware skips the entry and goes on to Windows Boot Manager, the next one in `BootOrder`.

### The image layout R5 Setup reads

The anyboot image is a hybrid: an MBR with the BFS system partition, an EFI system partition image, and El Torito for CDs. R5 Setup reads the partition table of the unpacked image to find the BFS partition (the system it copies) and the FAT EFI image (from which it takes the loader for `EFI/R5/R5X64.EFI`). It writes neither of them raw: the BFS volume is copied file by file into the new, larger partition, which is why no BFS grow is needed.

## 6. The start entry and the boot menu (S2)

- **Privilege:** R5 Setup enables `SE_SYSTEM_ENVIRONMENT_NAME` for its own process (administrators have it, it is off by default), as Windows' own tools do.
- **Entry:** `SetFirmwareEnvironmentVariableExW()` writes `Boot####` in the EFI global GUID, with the same bytes `distro/sudo/EfiBootEntry.cpp` writes: `LOAD_OPTION_ACTIVE`, description "R5 Operating System", a hard-drive device path node (partition number, start, size, GPT signature of the EFI partition, all from `MSFT_Partition`) and the file path `\EFI\R5\R5X64.EFI`. The encoder moves into the shared library (section 8) and `sudo_server` uses the same one, so the two can never differ. The first free `Boot####` number is used; an existing entry called "R5 Operating System" with the same path is reused.
- **Order:** R5's entry first in `BootOrder`, Windows Boot Manager's entry kept right after it (S2), read back after writing; when it does not read back, the old `BootOrder` is written again and the program says so. `BootNext` is set to R5 for the restart at the end.
- **Not bcdedit:** `bcdedit /set {fwbootmgr}` writes the same variables through Windows' boot configuration store, with text output that is translated per language. It stays the manual fallback the stick already shows (`INSTALLER.md` section 18, "No entry"), and R5 Setup shows the same lines when the firmware refuses the write.
- **Boot menu:** `R5BootMenu` is not written, so the loader uses its default: Windows after 10 seconds, the same as the stick. Changing that later is Settings' job (B9, #4992).
- **Only these variables:** `Boot####`, `BootOrder`, `BootNext`. Never Secure Boot variables, as the R5 side (`docs/EFI-RUNTIME.md`).

## 7. Uninstall from Windows (S9)

At the end of the install R5 Setup copies itself to `%ProgramFiles%\R5 Setup\` under a name that is never used again (`R5Setup-<time in hexadecimal>.exe`) and adds `HKLM\Software\Microsoft\Windows\CurrentVersion\Uninstall\R5OperatingSystem` (display name "R5 Operating System", publisher "R5 Operating System", the size of the two partitions, icon from the generator). Windows lists it under Settings › Apps › Installed apps.

Uninstall:

1. A red confirmation, like the stick's erase alert: "Remove R5 Operating System? Everything stored in R5, such as your documents and settings there, will be deleted. Windows and its files are not changed." with the tick "I understand that everything in R5 will be deleted." Cancel is the default button.
2. The start entry: its `Boot####` removed and its number taken out of `BootOrder`; `BootNext` cleared when it points at R5; `R5BootMenu` deleted.
3. `EFI/R5` deleted from the EFI partition. `EFI/Microsoft` and `EFI/BOOT` are not touched.
4. The two partitions deleted, found by their type GUIDs and names, on Windows' disk only. Before the first one goes, a journal of the uninstall is written (below).
5. `C:` grows back with `MSFT_Partition.Resize()` to its new `SizeMax`, which is only asked for after the partitions are gone, when the freed space follows `C:` directly (the layout R5 Setup made). Otherwise the space stays free. The last screen says which it was: Windows has its space back, the space is free and can be used in Disk Management, or R5's partitions were not found and no space changed.
6. Fast Startup is not changed. The screen before Uninstall says that it stays off if the person turned it off for R5, and how to turn it on again. The hardware clock stays local time, which is Windows' own setting.
7. The uninstall entry and `%ProgramFiles%\R5 Setup\` are removed. The uninstall runs from the copy in that folder, and Windows can only delete a running program at the next restart.

**An uninstall that stops halfway** (a power cut, a partition Windows does not let go, a `C:` that does not grow) can be done again. Its journal, `%ProgramData%\R5 Setup\remove.journal`, holds the disk, the Windows volume, both partitions with their own GUIDs, and whether the space follows `C:`. Without it, a second try would find no partitions and would not know that Windows still has to get the space. While that journal exists R5 Setup opens on the uninstall screen, and Uninstall goes on where it stopped. It only deletes a partition whose own GUID is in the journal.

**Install again before the restart.** What Windows deletes at the restart is a file name, whoever made that file. With one fixed name it would delete the uninstall program of the new R5. That is why every copy has a name of its own; the new uninstall entry points at the new copy, and only the old one goes.

The same steps, limited to the install's journal, are the undo of section 5. An R5 that the stick installed next to Windows is found the same way (type GUIDs, `EFI/R5`), so R5 Setup offers to remove it too when it is started on such a PC.

## 8. The program: language, licence, source, build (S7)

| Topic | Design |
|---|---|
| Language | C++20, Win32 for the window and controls, Direct2D and DirectWrite for the R5 drawing (square, light colours, section 9), WinHTTP, WMI (COM) for the Storage Management API, CNG for hashes. No .NET, no web view, no framework |
| Output | One `R5Setup.exe`, static C runtime, a manifest with `requireAdministrator`, per-monitor DPI awareness and Windows 10 1903 or later. No installer for the installer |
| Licence | MIT, SPDX headers, "R5 Operating System Contributors", like all R5 code |
| Source | `windows/setup/` (D2): the program, its resources and its build files. Not under `distro/`, which is copied into the Haiku tree |
| Shared with the installer | `distro/installcore/`, new, plain C++ without Haiku headers: the layout numbers and alignment (`install_align_up()`, `install_room_next_to_recovery()`, the recovery size), the copy rules of `EntryFilter` as a list both read, the EFI load option encoder of `EfiBootEntry.cpp`, the `R5BootMenu` layout, the account file edits and the call into `make_password_hash()`, the keymap table. The installer and `sudo_server` move onto it in the same pull request, so there is one copy |
| Haiku code in it | Only the file system pieces the Haiku build already runs on a host: `fs_shell` and the BFS add-on, MIT, built as they are with a Windows back end. Two `fs_shell` files keep a pointer in a `long`, which is 32 bits on Windows (`block_cache.cpp`, `hash.cpp`); R5 builds copies of them with that fixed in SPDX snippets (PR #5501). No Haiku application or interface kit code: no `BApplication`, `BWindow`, `BView` |
| Other code in it | Monocypher (`distro/security/monocypher`, CC0-1.0 or BSD-2-Clause, already in R5) for Ed25519 and Argon2id; XZ Embedded (0BSD) for the `.xz`. Both permissive; they go into `THIRD_PARTY_NOTICES.md` with the code pull request |
| Build | GitHub Actions on `windows-latest` with MinGW-w64 GCC from MSYS2 (UCRT64) and CMake (`.github/workflows/windows-setup.yml`); the same workflow will send the `.exe` to SignPath for signing and attach it to the release. Only there (owner, 14 Dec 2026): nothing is installed on the owner's PC to build R5 Setup; every build, also during development, runs on GitHub. GCC rather than MSVC (changed 14 Dec 2026, in the first code step): `fs_shell` and BFS are POSIX C++ that the Haiku build compiles with GCC, and they build with MinGW without changing a Haiku file. Signing does not depend on the compiler. No cross-build in WSL |
| Where it is offered | A file `R5Setup.exe` on every release next to the `.iso.xz`, and on the website's download page. R5 Setup always installs the newest release (section 4), so the program itself changes rarely, which matters for SmartScreen |

### Code signing and SmartScreen (S5)

| Option | What it is | Cost | Who Windows shows as publisher | Notes |
|---|---|---|---|---|
| **SignPath Foundation (chosen)** | Free signing for open-source projects; the certificate belongs to the Foundation | Free | "SignPath Foundation" | The project contains no proprietary code; everyone with signing rights uses MFA on SignPath and GitHub; the program and site carry "Free code signing provided by SignPath.io, certificate by SignPath Foundation"; the build is automated from checked-in source; a code signing policy is published (signpath.org, conditions). The application is reviewed by the Foundation |
| Microsoft Store (MSIX package) | Publish R5 Setup in the Store; the Store signs an MSIX package itself | Free for individuals since September 2025 (ID and selfie check) | A publisher display name chosen in the Store, likely "R5 Operating System" (not confirmed) | Microsoft's table: a Store install shows no SmartScreen prompt. **Not confirmed** that the Store accepts a program that makes partitions and writes the disk directly as administrator (an elevated full-trust package needs a restricted capability the Store reviews); only a test submission can tell. An `.exe` (not MSIX) in the Store must be signed by us anyway |
| Certum Open Source Code Signing | An OV certificate for open-source developers; the key stays in Certum's cloud (SimplySign) or on a card | From €69 (cloud) or €359 (with a card reader); valid at most 459 days since 27 Feb 2026 | "Open Source Developer" followed by the person's own legal name | The owner's real name on every file, which R5 avoids; reputation grows per file like the others |
| Microsoft Artifact Signing (formerly Trusted Signing) | Microsoft's service in Azure, Basic and Premium tiers, billed monthly from account creation | Monthly; the amount was not shown in the sources read | An individual's legal name, or a validated organization | **Not open to R5 today:** individuals only in the USA and Canada (quickstart). Organizations in the EU are listed now, but Microsoft's April 2025 announcement asked for three years of verifiable history, so a new foundation would not qualify while that rule holds (not confirmed whether it still does). An individual's name would be on every signed file |
| Unsigned | — | Free | "Unknown publisher" | SmartScreen shows "Windows protected your PC"; only for testers |

SmartScreen: since 2024 EV certificates no longer skip the warning; reputation grows per file and publisher with downloads, for OV, EV and Artifact Signing alike (Microsoft Learn, "SmartScreen reputation"). The first releases of R5 Setup may still show the warning for a while with any certificate. The download page says so in one line, with how to continue ("More info", then "Run anyway").

Recommendation (owner asked for the alternatives, 14 Dec 2026): SignPath Foundation stays the main route. Next to it, a test submission of R5 Setup to the Microsoft Store as an MSIX package, as soon as a tester version exists: free, possibly "R5 Operating System" as the publisher, and no SmartScreen prompt for Store installs, if the Store accepts an OS installer. Certum only if the owner accepts their own name on the program. Artifact Signing is not open to R5 today. Unsigned only for testers. The download from GitHub stays in any case; the Store is an extra way in.

What the Foundation asks (signpath.org/terms, read 14 Dec 2026), and where R5 Setup stands:

| Condition (their words, short) | R5 Setup |
|---|---|
| "OSI-approved Open Source license without commercial dual-licensing" | MIT, with Monocypher and XZ Embedded (permissive); no dual licence |
| No "proprietary, non open-source component" | None |
| "actively maintained" | Yes |
| "already be released in the form that should be signed" | **Not yet.** The first versions go out unsigned, as a pre-release for testers; R5 applies after that |
| "a certain verifiable reputation" for executable programs | Not defined by number. A public repository with releases, a website and users count; an unknown first program may be refused |
| "Announce system changes", "Provide uninstallation" | Sections 7 and 9: every change is listed before Install, uninstall in Installed apps |
| Built from source "in a verifiable way"; "Every release needs manual approval" | GitHub Actions build; the owner (or a person named by the owner) approves each signing request in SignPath |
| MFA for everyone with signing rights, on SignPath and GitHub | To set up before applying |
| A "Code signing policy" page with "Free code signing provided by SignPath.io, certificate by SignPath Foundation" | A page on the website, and the line in R5 Setup's About |

Acceptance is their decision ("no obligation to accept your project", no appeal). Raw disk writers and OS installers are not excluded by name. SignPath publishes no review time; projects report from about one week to six weeks, and one withdrew after more than a month without news ([sysmanage.org](https://sysmanage.org/SignPath/), [zenn.dev](https://zenn.dev/shm_7ec/articles/signpath-oss-code-signing?locale=en), [aloneguid.uk](https://www.aloneguid.uk/posts/2026/11/withdrawing-from-signpath-foundation), [amd/gaia#732](https://github.com/amd/gaia/issues/732)). Plan: apply as soon as a tester pre-release of R5 Setup exists, and never let a release of R5 wait for it. If they refuse, Artifact Signing is the fallback, which is a new choice for the owner (the publisher name).

Not verified: the free plan's limits (signing requests per month), the application form's questions (the apply page did not load its form), the current price and the countries of Artifact Signing, and how fast reputation grows for a signed file with few downloads.

Sources: [signpath.org](https://signpath.org/), [signpath.org/terms](https://signpath.org/terms), [SignPath for open source](https://about.signpath.io/product/open-source), [Artifact Signing pricing](https://azure.microsoft.com/en-us/pricing/details/artifact-signing/), [Artifact Signing quickstart](https://learn.microsoft.com/azure/artifact-signing/quickstart), [SmartScreen reputation](https://learn.microsoft.com/windows/apps/package-and-deploy/smartscreen-reputation), [DigiCert: EV-signed applications showing SmartScreen warnings](https://knowledge.digicert.com/alerts/ev-signed-application-showing-microsoft-defender-smartscreen-warnings), [Microsoft: code signing options](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/code-signing-options), [Windows blog: free registration for individual developers](https://blogs.windows.com/windowsdeveloper/2025/09/10/free-developer-registration-for-individual-developers-on-microsoft-store/), [Certum Open Source Code Signing](https://shop.certum.eu/open-source-code-signing-on-simplysign.html), [Microsoft, April 2025 announcement](https://techcommunity.microsoft.com/blog/microsoft-security-blog/-/4399713), [Microsoft Q&A: individuals outside the USA and Canada](https://learn.microsoft.com/en-us/answers/questions/5810735/cant-create-a-new-trusted-signing-individual-ident).

## 9. Screens

One window, about 800 × 580 at 100 % scaling, square, the R5 light colours (panel `#eef1f5`, fields `#ffffff`, controls `#f7f8fa` with border `#b4bcc8`, `docs/design/THEMING.md` A1), the yellow tab "R5 Operating System" drawn as R5's window tab inside a borderless Windows window, the same header as the stick's installer (pebble, small line, title), **Back** and **Next** at the bottom right. Windows' own title bar is not shown. No glass: a Windows program cannot use R5's compositor.

**The R5 tab on Windows (owner, 14 Dec 2026: "that would be cool").** Windows lets a program draw its own frame, as Chrome, Spotify and Steam do:

- The window keeps the normal styles (`WS_OVERLAPPEDWINDOW` without maximize), so Windows still treats it as an ordinary window: the taskbar, Alt+Tab, dragging to a screen edge. `WM_NCCALCSIZE` returns 0, so Windows draws no title bar or border of its own.
- `WM_NCHITTEST` answers `HTCAPTION` on the yellow tab, so the person drags the window by the tab as in R5, and `HTCLOSE` on the close box. A double-click on the tab does nothing (R5 Setup cannot be maximized).
- Windows 11 rounds window corners by default; `DwmSetWindowAttribute(DWMWA_WINDOW_CORNER_PREFERENCE, DWMWCP_DONOTROUND)` keeps them square, as R5's are.
- The tab is narrower than the window, so the strip beside it must be see-through. The window is a layered window (`WS_EX_LAYERED`, `UpdateLayeredWindow()` with per-pixel alpha), drawn with Direct2D: tab, frame and panel opaque, the rest transparent. Windows' own shadow follows the rectangle and would show beside the tab, so R5 Setup draws the shadow itself, in the same picture, the size of R5's `B_WINDOW_SHADOW_FULL` (`docs/LIBR5.md`, Window effects).
- Sizes and colours of the tab, the close box and the frame are read from `R5Decorator` (`distro/desktop/src/add-ons/decorators/R5Decorator/`) and written down in the code brief; the decorator itself cannot run on Windows (it is an app_server add-on). Keyboard focus and the active/inactive tab colours follow `WM_ACTIVATE`, as R5's tab does.
- Fallback: when layered drawing fails (a remote desktop session, an old graphics driver), a plain borderless rectangle with Windows' own shadow and the tab inside the window's top edge.

**The pebble (S8):** the header uses the generator's PNG at exactly the size it is drawn (`r5-symbol-64.png` for a 64-pixel header, a size the generator writes for each size the program shows), embedded at build time from the generator's output, never copied by hand, scaled or redrawn; the program's `.ico` is written by the same generator. This is a new exception to "The pebble" in `AGENTS.md`, decided by the owner on 14 Dec 2026, to be added there with the code pull request; `pebble-one-source` reads only `distro/`, so a check for `windows/` comes with it. At a Windows scaling the generator has no PNG for, the generator gets that size, the picture is never scaled.

The flow (texts are drafts for the mockup, section 0 of `INSTALLER.md` applies once the owner approves it):

```
 1 Welcome            2 Check your PC        3 Make room           4 Create your account
+--------------------+ +--------------------+ +--------------------+ +--------------------+
| (pebble)           | | ✓ UEFI, 64-bit     | | Windows   |  R5    | | Your name   [    ] |
| R5 Operating System| | ✓ Disk healthy     | | ██████████|░░░░░░  | | Username    [    ] |
| Install R5 next to | | ✗ Secure Boot is on| |   <======o=====>   | | Password    [    ] |
| Windows            | |   How to turn it   | | Windows 412 GB     | | Confirm     [    ] |
|                    | |   off…  (S4)       | | R5 64 GB           | | ▂▂▂▂ strength      |
| Keeps Windows and  | | ! Fast Startup on  | | (R5 Recovery 6 GB  | | This account is an |
| its files, makes   | |   [Turn it off]    | |  included)         | | administrator.     |
| room for R5.       | | ✓ BitLocker off    | |                    | |                    |
|            [Next]  | |      [Back] [Next] | |      [Back] [Next] | |      [Back] [Next] |
+--------------------+ +--------------------+ +--------------------+ +--------------------+

 5 Check and install    6 Installing           7 Restart
+--------------------+ +--------------------+ +--------------------+
| R5 2026.1 Build N  | |                    | | R5 is installed    |
| Disk  Internal ... | |     (pebble)       | |                    |
| Room  64 GB  Change| |                    | | Your PC restarts   |
| Account Anna Change| | Downloading R5     | | into R5 in 10      |
| Location NL  Change| | ████████░░░░  62 % | | seconds.           |
| Keyboard US  Change| | About 4 minutes    | |                    |
| [ ] I have a backup| | left               | |  [Restart later]   |
| [Download file I   | | Keep the charger   | |  [Restart now]     |
|  have] [Install]   | | connected.         | |                    |
+--------------------+ +--------------------+ +--------------------+
```

- **Welcome:** what it does in one sentence, and a link "What changes on my PC?" that lists: Windows gets smaller, R5 gets its own space, R5's start menu chooses Windows after 10 seconds, nothing in Windows' files changes.
- **Check your PC:** one line per check of section 2, a tick, a warning or a cross; a cross explains what to do and Next stays gray (Secure Boot, BitLocker); Fast Startup has its own button (S11).
- **Make room:** the bar of the disk with Windows and R5, the slider between the smallest R5 and what Windows can give, 64 GB chosen in advance; Recovery's 6 GB counted in, named in small text.
- **Create your account:** the stick's four fields and texts (T14, P11), the strength bar with the same rules.
- **Check and install:** every choice with Change (location, keyboard and language taken from Windows, S10); the backup tick (T10); "I already have the file" (S12); Install opens a confirmation first: "Windows will get smaller and R5 is written into the new space. Your files in Windows stay where they are."
- **Installing:** download, check, shrink, write R5, write Recovery, add R5 to the start list: one bar with the step above it and the time left (T15), the pebble still (no animation in the Windows program). Cancel asks first and undoes (section 5).
- **Restart:** counts down 10 seconds and restarts with `BootNext` set to R5, as Done on the stick; "Restart later" closes the program, and R5's entry is used at the next restart. Without an entry the stick's `bcdedit` lines are shown and nothing restarts by itself.

Mockup: `docs/design/windows-setup-mockup/windows-setup.html` (14 Dec 2026), every screen above plus the BitLocker, decrypting, failed, no-entry, power-cut and remove screens. **Approved by the owner, 14 Dec 2026**, with its draft texts and the R5 tab on Windows (below). The program differs from it in one text (29 Dec 2026, from the review of #5501): the Welcome screen of the mockup says "Fast Startup is turned off", but Setup only does that when the person presses the button (S11). The program says "If Fast Startup is on, Setup asks you to turn it off." From now on the mockup is the specification, as section 0 of `INSTALLER.md` says for the installer: a difference in the code is a stop, and a later change goes into the mockup first.

## 10. Risks, as design steps

| Risk | Design step |
|---|---|
| Writing outside R5's partitions | The disk device of section 5 refuses any offset outside the partition it was opened for, before the write reaches Windows; Windows refuses writes in mounted volumes as a second guard; partitions are found by the offsets Windows itself returned when it made them, checked again against their type GUID before the first write |
| A shrink that damages Windows | Only Windows shrinks (`MSFT_Partition.Resize`), after Windows' own online scan; R5 Setup never writes NTFS |
| A second copy of the installer that drifts | `distro/installcore/` (section 8): one layout, one copy rule list, one entry encoder, one account writer; the installer and `sudo_server` use it in the same pull request; a test compares R5 Setup's result on a disk image with the stick's result on the same layout (section 11) |
| BFS code on Windows | The same BFS add-on the build already runs on Linux; R5 Setup runs Haiku's `checkfs` (`bfs_shell`'s `command_checkfs.cpp`) on both volumes after writing, and undoes on any error |
| Half-written install | The journal, the undo, the entry written last (section 5) |
| Firmware refuses or drops the entry | The stick's `bcdedit` lines; F12 reaches R5; Windows or a firmware update may put Windows Boot Manager first again, as on the stick (`INSTALLER.md` section 18) |
| BitLocker recovery screen | BitLocker is off before anything changes (S3), so Windows cannot ask for the key after Secure Boot goes off or R5's loader enters the start chain |
| A password in the clear | Only in R5 Setup's memory, hashed with Argon2id, cleared after; not in the journal, a log, the command line or a crash dump setting the program controls |
| SmartScreen blocks the download | Signed (S5); the download page explains the first-run warning; the program itself changes rarely, so its reputation lasts |
| A tampered download | Ed25519 signature of `SHA256SUMS` with the R5 release key in the program, then SHA-256; nothing is written before both pass |
| Laptop goes to sleep or loses power while writing | `SetThreadExecutionState()` keeps it awake; the charger check; the journal for a power cut |
| Antivirus blocks raw disk writes | Some antivirus programs block writes to `\\.\PhysicalDrive`; the write error leads to the undo and a sentence that names the antivirus as a likely reason. Not tested |

## 11. Test plan

Nothing of this has run. In order:

1. **Shared library, no hardware.** Unit tests of `distro/installcore/` on Linux (WSL, outside the shared Haiku tree) and on the Windows runner: the layout numbers for a table of disk sizes, the load option bytes against what `sudo_server` writes for the same partition, the account files against the installer's, the Argon2id string against `make_password_hash()`.
2. **BFS on Windows.** On the Windows runner: initialize a BFS volume in a file, copy a released image's BFS volume into it, then `checkfs`; mount that file in R5 (QEMU) and compare the file list and attributes with the stick's install.
3. **A virtual disk in Windows.** R5 Setup with a test switch that takes a VHDX instead of Windows' own disk and writes the EFI variables to a file instead of the firmware. The VHDX (GPT, an EFI partition, an NTFS volume with files) is attached with Windows' Disk Management, so the shrink, the new partitions and the raw writes go through the real Windows code. The VHDX is then converted to a raw image and started in QEMU with OVMF, with the variables of the file in `OVMF_VARS`: R5's menu, Windows by default after 10 seconds, R5 starts, the account signs in, Recovery starts from Advanced options. Then uninstall on the VHDX and check that `C:` has its size back and nothing of R5 is left.
4. **Windows in a virtual machine.** Windows 11 in QEMU with OVMF (Secure Boot off in the firmware) or VirtualBox with EFI: the real program, the real `SetFirmwareEnvironmentVariableExW()`, the restart into R5, the restart into Windows from R5's menu, the uninstall. The power cut: the VM is reset during "Writing R5" and at the next sign-in the undo must leave the disk as before. Secure Boot on (OVMF with the Microsoft keys enrolled) must stop at the check.
5. **Real Windows PCs.** Only here: how a real firmware treats the new entry and `BootOrder` (some firmware drops entries it did not make, or puts Windows first again), the firmware's own boot menu, SmartScreen with the signed program, device encryption with a real TPM and its decryption, Fast Startup, antivirus programs blocking raw writes, Windows Update during the restart, and a real disk's speed for the time left. One AMD and one Intel PC, each with Windows 11; a backup of each first.

What only a real Windows PC can show: points of step 5. QEMU and VirtualBox have no vendor firmware, no real TPM-backed device encryption (a software TPM is close, not the same) and no SmartScreen reputation.

## 12. Open technical questions for the code brief

- Two volumes in one `fs_shell`: the VFS already supports several mounts (section 5); the first code step proved the BFS add-on mounts two volumes at once there (PR #5501). The owner chose the direct copy, BFS to BFS (14 Dec 2026: the neatest solution). If the add-on cannot mount two volumes, that is fixed in R5's copy of `fs_shell`, not worked around with a temporary folder on `C:`; any other way goes back to the owner first.
- How the installer's `EntryFilter` rules become a list both programs read without changing the installer's behaviour.
- The keymap table: which Windows keyboard layouts map to which R5 keymaps (the Keymap preference's list).
- SignPath's application and the signing policy page for the repository.
