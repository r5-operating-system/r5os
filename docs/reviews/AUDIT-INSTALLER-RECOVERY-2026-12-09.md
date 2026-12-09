<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Deep audit of the R5 installer and recovery (9 December 2026)

- **Target audited:** `origin/main` of `r5-operating-system/r5os` at commit `640f18142e` (9 Dec 2026).
- **Method:** Static code audit only. No code was modified, no build was run, no PR was opened, and nothing was posted on GitHub. Every claim below is marked **Verified in code** (read directly on `origin/main`) or **Suspected** (inferred from code paths without a runtime trace).
- **Out of scope (known, not reported as findings):** Restore stub (`"This version of recovery cannot do this yet"`), gray `"Install next to Windows"` / unwired NTFS resize, no glass in Safe mode, 8-colour EFI console.

---

## Summary of findings

| ID | Severity | Category | Short description |
|---|---|---|---|
| A1 | **Critical** | Data loss | Recovery falls back to a BFS partition on *another* fixed disk and Erase formats it without verifying same-disk ownership |
| A2 | **Critical** | Data loss | Disk/partition minimum-size checks omit GPT and 1 MiB alignment overhead, erasing user data before failing with `B_DEVICE_FULL` |
| A3 | **Critical** | Boot path / Integrity | Automatic boot falls through to the `R5 recovery` partition without setting `r5 recovery`, mounting recovery read-write with swap enabled |
| A4 | **High** | Security | Path traversal and symlink following on the untrusted R5 volume in `recovery_home_owners()`, `Copy files`, and pre-auth `_UseVolumeLanguage()` |
| A5 | **High** | Data usability / Honest UI | `Copy files` aborts on the first symlink when copying to FAT32/exFAT, then falsely claims `"Nothing has been changed."` |
| A6 | **High** | Data usability | `AutoMounter` and `RecoveryVolumes` require `IsRemovableMedia()`/`IsRemovable()`, ignoring USB disks that report `RMB=0` |
| A7 | **High** | Recovery lockdown | `MountArchivedVisitor` in `mount_server` and `"Mount all"` / action handlers in DriveSetup bypass the recovery partition lock |
| A8 | **High** | Security | Recovery sign-in uses optimizable `memset()` on password memory and leaks/frees unwiped password on thread spawn/resume failure |
| A9 | **Medium** | Correctness | `MainVolume::FindAndMount()` uses a stale `BPartition*` after `Mount()`, leaks mounts of non-R5 BFS partitions, and stops after the first BFS partition |
| A10 | **Medium** | Honest UI / Correctness | When no R5 volume is found, Recovery promises Erase still works and leaves the link enabled, but passes `partition_id = -1` and always fails |
| A11 | **Medium** | Robustness | Switching language on `"Check and install"` drops the password but keeps `Install` enabled on the overview screen, failing after the erase alert |
| A12 | **Medium** | Robustness | `DiskList::Scan()` ignores `device.GetPath(&path)` failure and calls `strstr(NULL, "/usb/")` (SIGSEGV) |
| A13 | **Medium** | Security | `r5_write_text_file()` creates recovery `shadow` with default umask (`0644`) before `SetPermissions(0600)`, without `O_NOFOLLOW` or atomic rename |
| A14 | **Medium** | Correctness / Honest UI | `Copy files` tells the user `"You can take out the USB disk"` without unmounting it, and `skipUsers` fails to exclude `home/users` on single-user installs |
| A15 | **Low** | Honest UI | Roll back screen shows an empty list and gray button on a fresh install with no explanation; `AutoMounter` alert names Haiku instead of R5 |
| A16 | **Low** | Robustness | Resource/thread leaks, stop-vs-finish race in `InstallWindow`, boot menu recovery fallback/rescan gaps, and `HomeLock` stripping `+x` on `~/` scripts |

**Totals:** 3 critical, 5 high, 6 medium, 2 low (16 findings).

---

## Detailed findings

### A1 — Critical — Recovery can erase a BFS partition on a different fixed disk

- **Where (Verified in code):**
  - `distro/rest/src/apps/recovery/RecoveryVolumes.cpp:69-91` (`MainVolumeVisitor::Visit`, `Chosen`)
  - `distro/rest/src/apps/recovery/RecoveryVolumes.cpp:144-187` (`MainVolume::FindAndMount`)
  - `distro/rest/src/apps/installer/WorkerThread.cpp:2339-2353` (`WorkerThread::_PerformR5Erase`)
- **What is wrong:** `MainVolumeVisitor::Chosen()` returns `fSameDisk >= 0 ? fSameDisk : fFirst`, falling back to the first BFS partition on *any other* fixed disk if the recovery disk has no BFS partition. `MainVolume::FindAndMount()` then stores that foreign partition's ID as `fPartitionID` and names it generically `"Internal disk (%s)"` (`RecoveryVolumes.cpp:184`). On the worker side, `WorkerThread::_PerformR5Erase()` checks that `id != bootPartition->ID()`, not a recovery partition, and BFS, but **never checks that `partition->Device()->ID() == bootDevice.ID()`**.
- **Failure scenario:** A computer has two internal disks: Disk 1 (R5 + Recovery, where the R5 partition was deleted or damaged) and Disk 2 (a second R5/Haiku installation or a BFS data disk with `/system/packages`). The user boots Recovery from Disk 1 and clicks `"Forgot your password? Erase everything and install R5 again…"` (which requires no administrator password). Recovery mounts Disk 2's BFS partition as `MainVolume`, displays `"All accounts and all files on this computer..."` without naming which disk or partition, and `_PerformR5Erase()` formats Disk 2's BFS partition, destroying the other OS/data.
- **Proposed fix:**
  1. Restrict `MainVolumeVisitor` to partitions on `fBootDevice` only (`partition->Device()->ID() == fBootDevice`); do not fall back to other disks.
  2. In `WorkerThread::_PerformR5Erase()`, enforce `device.ID() == bootDevice.ID()` (and fail closed if `FindPartitionByMountPoint("/boot", ...)` fails) before calling `r5_initialize_partition()`.
  3. Name the specific disk model and partition size in Recovery's erase alert (`RecoveryWindow.cpp:1169-1177`).
- **Same mistake elsewhere in the stack:** `distro/kernel/src/system/boot/loader/menu.cpp:1285-1304, 1345-1349` (`find_mounted_recovery_volume` / `mount_recovery_partition`) also falls back to a recovery partition on another disk when the boot disk has none; while read-only, if combined with A1 it causes Recovery from Disk B to operate on Disk A.

---

### A2 — Critical — Minimum-size checks omit GPT and 1 MiB alignment overhead, erasing data before failing

- **Where (Verified in code):**
  - `distro/rest/src/apps/installer/DiskList.cpp:463-464, 597-600` (`DiskList::Scan`)
  - `distro/rest/src/apps/installer/WorkerThread.cpp:990-995, 1014-1062, 1100-1105, 1126-1139` (`_PrepareWholeDisk`, `_CreateR5AndRecovery`)
  - `distro/rest/src/apps/installer/WorkerThread.cpp:1257-1261, 1278-1307` (`_PreparePartition`)
- **What is wrong:**
  1. **Erase disk mode:** `DiskList::Scan()` marks a disk selectable when `disk->size >= fMinimumSize + R5_RECOVERY_PARTITION_SIZE` (`DiskList.cpp:597-598`), and `_PrepareWholeDisk()` checks the same (`WorkerThread.cpp:990`). However, GPT headers + 1 MiB start alignment + backup GPT at the end of the disk + 1 MiB alignment between EFI, R5, and Recovery consume at least 2–3 MiB of overhead. `_PrepareWholeDisk()` first deletes all existing partitions (`:1014-1032`), writes a new GPT (`:1039-1062`), and creates/formats the 256 MiB EFI partition (`:1089-1098`), and *only then* calls `_CreateR5AndRecovery()`. Because `end` is rounded down to 1 MiB and `bfsOffset` is at 1 MiB + 256 MiB, `bfsSize` is ~2 MiB smaller than `minimum - efiSize`, so `_CreateR5AndRecovery()` returns `B_DEVICE_FULL` (`:1135-1139`).
  2. **Partition mode (no existing recovery):** `_PreparePartition()` checks `partition->Size() >= minimum + R5_RECOVERY_PARTITION_SIZE` (`:1257`), then **deletes the user's partition** (`:1294-1302`), and then calls `_CreateR5AndRecovery()`. If the deleted partition's offset or end was not 1 MiB-aligned, `align_up(offset)` and `align_down(end)` shrink `bfsSize` below `minimum` and fail with `B_DEVICE_FULL` after deleting the partition.
- **Failure scenario:** A user selects a disk or partition right at the minimum size threshold (e.g. an 18 GiB virtual disk or an unaligned 18 GiB partition). The UI accepts it as selectable, the user confirms the erase alert, the installer deletes all existing partitions and writes a new GPT/EFI, and then fails with `Error: No space left on device while preparing the disk`. The user's previous system and files are already gone.
- **Proposed fix:**
  1. Add an explicit alignment/GPT overhead margin (e.g. `4 MiB` for whole disk, `2 MiB` for partition/free-space) to the required size in `DiskList::Scan()`, `_PrepareWholeDisk()`, and `_PreparePartition()`.
  2. In `_PreparePartition()` (lines 1278-1305), compute the exact aligned `bfsSize` and `recoverySize` *before* calling `parent->DeleteChild()` (`:1295`), and refuse with `B_DEVICE_FULL` with `changed = false` if it does not fit.
  3. In `_PrepareWholeDisk()`, pass a real minimum EFI size (e.g. `kR5EFISize - kR5Alignment` instead of `0`) to `r5_create_partition()` at line 1091.
- **Same mistake elsewhere in the stack:** `R5_INSTALL_FREE_SPACE` (`WorkerThread.cpp:1347-1357`) already aligns `offset` and `end` before checking `size < needed`, so it is safe before writing; `_PrepareWholeDisk` and `R5_INSTALL_PARTITION` should follow that same pre-check pattern.

---

### A3 — Critical — Boot loader automatic boot mounts the recovery partition read-write with swap enabled

- **Where (Verified in code):**
  - `distro/kernel/src/system/boot/loader/vfs.cpp:760-780` (`get_boot_file_system`)
  - `distro/kernel/src/system/kernel/fs/vfs_boot.cpp:502-565` (`vfs_mount_boot_file_system`)
  - `haiku/src/system/kernel/vm/VMAnonymousCache.cpp:1610-1612` (`swap_init_post_modules`)
- **What is wrong:** `menu.cpp:1505` hides the recovery partition from `"Select Boot Volume/State"` and `menu.cpp:1403` sets `R5_BOOT_VOLUME_RECOVERY = true` when the user chooses `"R5 Operating System, recovery…"`. However, **automatic boot** in `get_boot_file_system()` (`distro/kernel/src/system/boot/loader/vfs.cpp:760-780`) iterates over all partitions returned by `platform_get_boot_partitions()` without skipping `R5 recovery` partitions and without setting `R5_BOOT_VOLUME_RECOVERY`. In `vfs_boot.cpp:502-565`, `bfs:write_overlay` and `B_MOUNT_READ_ONLY` (and `gReadOnlyBootDevice = true`, which disables swap in `VMAnonymousCache.cpp:1610`) are ONLY enabled when `bootVolume.GetBool(R5_BOOT_VOLUME_RECOVERY, false)` is `true`.
- **Failure scenario:** The main R5 BFS partition is corrupted or partially formatted (e.g., power cut during Erase or filesystem corruption). The user reboots without holding Space/Esc. `get_boot_file_system()` skips the unmountable R5 partition, mounts the `R5 recovery` BFS partition on the same disk, and boots it with `R5_BOOT_VOLUME_RECOVERY == false`. The kernel mounts the recovery partition **read-write** without `write_overlay` and enables swap on it. `syslog`, `mount_server` settings, swap file creation, and any runtime writes modify the recovery partition on disk, breaking the read-only lockdown contract (`docs/design/INSTALLER.md`, section 16).
- **Proposed fix:**
  1. In `distro/kernel/src/system/boot/loader/vfs.cpp` (`get_boot_file_system()`), skip partitions with `r5_is_recovery_partition_type(partition->type)` during normal automatic boot (or if falling back to recovery intentionally, explicitly set `gBootParams.SetBool(R5_BOOT_VOLUME_RECOVERY, true)`).
  2. **Defense in depth in `distro/kernel/src/system/kernel/fs/vfs_boot.cpp:502-539`:** Whenever `r5_is_recovery_partition_type(bootPartition->Type())` is true, *always* force `fsName = "bfs:write_overlay"`, `readOnly = true`, and `mountFlags = B_MOUNT_READ_ONLY` regardless of whether `R5_BOOT_VOLUME_RECOVERY` was set by the loader.
- **Same mistake elsewhere in the stack:** None in the kernel; `menu.cpp` already guards the interactive menu paths.

---

### A4 — High — Path traversal and symlink following on the untrusted R5 volume in Recovery

- **Where (Verified in code):**
  - `distro/rest/src/apps/recovery/RecoveryVolumes.cpp:302-345` (`recovery_home_owners`)
  - `distro/rest/src/apps/recovery/RecoveryWindow.cpp:1270-1272` (`RecoveryWindow::_Copy`)
  - `distro/rest/src/apps/recovery/RecoveryActions.cpp:137-148, 176-177` (`make_unique_folder`, `copy_thread`)
  - `distro/rest/src/apps/recovery/RecoveryApp.cpp:98-125` (`RecoveryApp::_UseVolumeLanguage`)
- **What is wrong:** Recovery runs as uid 0 and mounts an untrusted R5 volume. While `R5Admin.cpp:1332` (`read_volume_account_file`) properly uses `r5_admin_open_nofollow()`, Recovery's own volume readers do not:
  1. `recovery_home_owners()` (`RecoveryVolumes.cpp:304`) opens `<root>/system/settings/etc/passwd` with `open(..., O_RDONLY | O_NOFOLLOW)`, which does not prevent intermediate symlinks (`system`, `system/settings`, `system/settings/etc`).
  2. `recovery_home_owners()` (`RecoveryVolumes.cpp:326-334`) validates the `passwd` home field only with `home.StartsWith("/boot/home/users/")` and then calls `stat()` (following symlinks and `..`). A crafted `passwd` line with `home = /boot/home/users/../../../../boot/system/settings/etc` passes the check, and `Copy files` copies arbitrary root-readable files from the running recovery system or outside the home.
  3. `RecoveryWindow::_Copy()` (`RecoveryWindow.cpp:1270`) uses `owner->realName` (from untrusted `passwd` GECOS) directly as the folder name passed to `make_unique_folder()` (`RecoveryActions.cpp:137-148`), which concatenates `parent << '/' << name` without rejecting `/` or `..`. A `realName` like `../../foo` creates folders and writes outside `"R5 files <day>"` on the target drive.
  4. `RecoveryApp::_UseVolumeLanguage()` (`RecoveryApp.cpp:103-124`) runs **before any administrator signs in**, following symlinks on `<root>/home/config/settings/Key_map` and `Locale settings`, unflattening an untrusted `BMessage` and installing a keymap as root before authentication.
- **Failure scenario:** An attacker with physical or offline write access to the R5 volume plants a `passwd` entry with `..` in the home or real name field, or symlinks `Key_map`/`Locale settings` to a crafted file. Booting Recovery executes the keymap/locale load before sign-in, and running `Copy files` traverses out of the home directory or target backup folder.
- **Proposed fix:**
  1. In `recovery_home_owners()`, use `r5_admin_open_nofollow(root, "system/settings/etc/passwd", O_RDONLY)`, reject any `home` containing `..` or extra `/` after `/boot/home/users/`, and verify the home directory with `r5_admin_open_nofollow()` + `fstat()` (`st_dev == volumeDev`, `S_ISDIR`).
  2. Sanitize `home->name` in `RecoveryWindow::_Copy()` and `make_unique_folder()` (reject or replace `/`, `\`, leading `.`, and `..`, or use `owner->login` after `r5_admin_valid_login_name()`).
  3. In `RecoveryApp::_UseVolumeLanguage()`, open `Locale settings` and `Key_map` via `r5_admin_open_nofollow()` with a small size cap (e.g. 64 KiB) and verify `st_dev` matches the mounted volume.
- **Same mistake elsewhere in the stack:** `RecoveryVolumes.cpp:250-252` (`recovery_package_states`) also calls `opendir("<root>/system/packages/administrative")` without `r5_admin_open_nofollow()`.

---

### A5 — High — `Copy files` aborts on the first symlink on FAT32/exFAT and falsely reports `"Nothing has been changed."`

- **Where (Verified in code):**
  - `distro/rest/src/apps/recovery/RecoveryActions.cpp:104-126, 176-196` (`HomeFilter`, `copy_thread`)
  - `haiku/src/apps/installer/CopyEngine.cpp:427-446` (`CopyEngine::_Copy`)
  - `distro/rest/src/apps/recovery/RecoveryWindow.cpp:1381-1410` (`RecoveryWindow::_Failed`)
- **What is wrong:** `RecoveryActions.cpp` uses the installer's `CopyEngine` (built for BFS-to-BFS system copies) to copy user homes to external drives (almost always FAT32 or exFAT). `CopyEngine::_Copy()` (`CopyEngine.cpp:427-446`) unconditionally calls `dstFolder.CreateSymLink(...)` for every symlink and returns an error immediately on failure (`B_UNSUPPORTED` / `B_READ_ONLY_DEVICE` on FAT32/exFAT). Every R5 home contains symlinks (e.g. `~/Desktop/*`, `~/config/settings/...`). When `CopyEngine::Copy()` aborts, `RecoveryWindow::_Failed()` maps any error other than `B_DEVICE_FULL`, `B_READ_ONLY_DEVICE`, `B_DEV_NO_MEDIA`, or `B_DEV_NOT_READY` to `"Nothing has been changed."` (`RecoveryWindow.cpp:1404`), even though `"R5 files <day>"` and partial files were already written to the USB drive.
- **Failure scenario:** A user boots Recovery to back up their home folder to a FAT32 USB stick before erasing their computer. `Copy files` creates `"R5 files 9 December/<user>"`, copies a few files, hits the first symlink in `~/Desktop`, and aborts with `"Something went wrong — Nothing has been changed."` The user cannot back up their files to any FAT32/exFAT stick.
- **Proposed fix:**
  1. Detect whether the target volume supports symlinks (or handle `B_UNSUPPORTED` / `B_READ_ONLY_DEVICE` / `EOPNOTSUPP` in `HomeFilter` or a copy flag) so symlinks are skipped with a syslog warning when copying to FAT32/exFAT (and never followed, to avoid escaping the home or looping).
  2. In `RecoveryWindow::_Failed()`, pass a `bool targetChanged` (or check `fAction == kActionCopy`) and never print `"Nothing has been changed."` when files/folders have already been created on the USB disk.
- **Same mistake elsewhere in the stack:** `WorkerThread.cpp:1659-1664` already ran into the analogous FAT32 limitation for BFS attributes (`r5_copy_file_data()` had to replace `BCopyEngine` for the FAT32 EFI partition).

---

### A6 — High — `AutoMounter` and `RecoveryVolumes` ignore USB disks that report `RMB=0` (`IsRemovableMedia() == false`)

- **Where (Verified in code):**
  - `distro/smb/src/servers/mount/AutoMounter.cpp:399-400, 415-416` (`MountVisitor::Visit`)
  - `distro/rest/src/apps/recovery/RecoveryVolumes.cpp:421-425` (`recovery_copy_targets`)
- **What is wrong:** Both `AutoMounter.cpp:415` (`if (r5_is_recovery_system() && !partition->Device()->IsRemovableMedia()) return false;`) and `RecoveryVolumes.cpp:423` (`if (... || !volume.IsRemovable() || ...) continue;`) check **only** the SCSI/ATAPI removable-media bit (`IsRemovableMedia()` / `BVolume::IsRemovable()`). External USB hard drives, USB SSDs, and QEMU `usb-storage` drives (without `removable=on`) report `RMB=0`, so `IsRemovableMedia()` and `volume.IsRemovable()` are `false`. By contrast, `AutoMounter.cpp:174-176` (`r5_is_personal_volume()`) and `DiskList.cpp:504-505` explicitly treat `/dev/disk/usb/` and `/dev/disk/mmc/` as removable/external.
- **Failure scenario:** A user plugs in an external USB SSD/HDD (or a QEMU `usb-storage` FAT32 disk) in Recovery to back up their files. `mount_server` refuses to auto-mount it (and even if mounted manually via Terminal, `recovery_copy_targets()` filters it out because `volume.IsRemovable()` is `false`). `Copy files` continues to display `"Connect a USB drive or an external disk."`
- **Proposed fix:**
  1. Add a shared helper (e.g. `r5_is_external_device(const BDiskDevice* device)` checking `IsRemovableMedia()` OR device path starting with `/dev/disk/usb/` or `/dev/disk/mmc/`, excluding the boot disk).
  2. Use it in `AutoMounter.cpp:399, 415` and in `RecoveryVolumes.cpp:420-446` (via `BDiskDeviceRoster::FindPartitionByVolume()` or checking `fs_info.device_name` for `/dev/disk/usb/` and `/dev/disk/mmc/`).
- **Same mistake elsewhere in the stack:** `RecoveryVolumes.cpp:72` (`MainVolumeVisitor::Visit`) uses `partition->Device()->IsRemovableMedia()` to skip removable disks when searching for the main R5 volume; a USB HDD with `RMB=0` would be treated as a fixed disk there too (mitigated once A1 restricts `MainVolumeVisitor` to `fBootDevice`).

---

### A7 — High — `mount_server` archived mounts and DriveSetup `"Mount all"` / action handlers bypass the recovery partition lock

- **Where (Verified in code):**
  - `distro/smb/src/servers/mount/AutoMounter.cpp:517-529` (`MountArchivedVisitor::Visit`)
  - `distro/rest/src/apps/drivesetup/MainWindow.cpp:195-215` (`MountAllVisitor::Visit`)
  - `distro/rest/src/apps/drivesetup/MainWindow.cpp:1450-1483` (`MainWindow::_UpdateMenus`)
- **What is wrong:**
  1. `AutoMounter.cpp:411` (`MountVisitor::Visit`) and `:985` (`_MountVolume`) skip `r5_is_recovery_partition_type()`, but `MountArchivedVisitor::Visit()` (`:517-529`) does **not** check `r5_is_recovery_partition_type()` or `r5_is_recovery_system()`.
  2. In DriveSetup, `MountAllVisitor::Visit()` (`MainWindow.cpp:195-215`) mounts every partition via `r5_mount(partition)` without skipping `r5_is_recovery_partition_type()`.
  3. DriveSetup's `_UpdateMenus()` (`MainWindow.cpp:1450-1461`) disables the Format/Change/Delete/Mount/Unmount menu items for the recovery partition, but leaves `fOpenDiskProbeMenuItem` (`:1479`) and `fMountAllMenuItem` (`:1482`) enabled, and the message handlers (`_Mount`, `_Delete`, `_Initialize`) do not re-check `r5_is_recovery_partition_type()` defensively.
- **Failure scenario:** An administrator opens DriveSetup (elevated to root) and clicks `Partition → Mount all`. DriveSetup mounts the "locked" `R5 Recovery` partition read-write. On shutdown, `AutoMounter::QuitRequested()` archives all mounted volumes; on every subsequent boot, `MountArchivedVisitor` automatically mounts `R5 Recovery` read-write.
- **Proposed fix:**
  1. In `AutoMounter.cpp`, skip `r5_is_recovery_partition_type(partition->Type())` (and fixed disks when `r5_is_recovery_system()`) in `MountArchivedVisitor::Visit()` and `ArchiveVisitor::Visit()`.
  2. In DriveSetup `MainWindow.cpp`, skip `r5_is_recovery_partition_type(partition->Type())` in `MountAllVisitor`, disable `fOpenDiskProbeMenuItem` on the recovery partition, and reject recovery partitions inside `_Mount()`, `_Delete()`, `_Initialize()`, and `_Change()`.
- **Same mistake elsewhere in the stack:** `distro/rest/src/bin/mountvolume.cpp:190` intentionally skips recovery on `-all`/`-allbfs` while still allowing explicit mount by name (documented in comment); `MountMenu.cpp:191` properly skips it.

---

### A8 — High — Recovery sign-in password memory is not securely wiped and leaks on thread failure

- **Where (Verified in code):**
  - `distro/rest/src/apps/recovery/RecoveryWindow.cpp:212-216` (`sign_in_thread`)
  - `distro/rest/src/apps/recovery/RecoveryWindow.cpp:1108-1127` (`RecoveryWindow::_SignIn`)
- **What is wrong:**
  1. `sign_in_thread()` wipes `job->password` using plain `memset(buffer, 0, job->password.Length())` right before `delete job;`. Compilers are allowed to eliminate this dead store (unlike `BSecurityKit::BSecureBuffer::WipeMemory()`, which is already linked into `Recovery` via `libr5security.so`).
  2. In `RecoveryWindow::_SignIn()`, if `spawn_thread()` fails (`:1119-1122`), `delete job;` frees `job->password` without wiping it.
  3. `resume_thread(thread)` at `:1126` ignores its return value: on failure, `job` (with plaintext password) and `thread` are leaked, and `fBusy` remains `true` forever, permanently locking the sign-in button.
- **Failure scenario:** Under memory pressure or after compiler optimization, the administrator's plaintext password remains in Recovery's heap (which runs as root). If `resume_thread()` fails, the user is stuck on the sign-in screen with a permanently disabled Sign in button.
- **Proposed fix:** Store the password in `BSecurityKit::BSecureBuffer` (or wipe with `BSecurityKit::BSecureBuffer::WipeMemory()` in `~SignInJob()`), check `resume_thread(thread) != B_OK` (killing the thread, resetting `fBusy = false`, re-enabling `fNextButton`, and deleting `job`), and wipe on every exit path.
- **Same mistake elsewhere in the stack:** Checked `InstallWindow.cpp:1991`, `WorkerThread.cpp:409, 852, 1632`, `R5Admin.cpp:77, 170, 329`, and `SudoServer.cpp:517`: all of those properly use `BSecureBuffer::WipeMessageField()` or volatile `wipe_memory()`. Recovery is the only place still using plain `memset()`.

---

### A9 — Medium — `MainVolume::FindAndMount()` uses a stale `BPartition*`, leaks mounts, and stops at the first BFS partition

- **Where (Verified in code):**
  - `distro/rest/src/apps/recovery/RecoveryVolumes.cpp:69-91, 152-181` (`MainVolumeVisitor`, `MainVolume::FindAndMount`)
- **What is wrong:**
  1. After `partition->Mount(NULL, B_MOUNT_READ_ONLY)` (`:161`), `FindAndMount()` calls `partition->GetMountPoint(&mountPoint)` (`:170`) on the **same** `BPartition*` without re-fetching via `roster.GetPartitionWithID(id, &device, &partition)` and reading the mount point from `partition->GetVolume()` / `GetRootDirectory()`. As documented in `WorkerThread.cpp:1417-1423`, `BPartition::Mount()` updates the device and can invalidate `partition` or cause `GetMountPoint()` to return a fabricated path.
  2. If the first BFS partition on the boot disk is a data partition without `/system/packages` (`:177-180`), `FindAndMount()` returns `B_ENTRY_NOT_FOUND` without unmounting it and without checking any other BFS partition on the same disk.
- **Failure scenario:** A disk has a BFS data partition before the R5 system partition (possible in `"Choose a partition myself"` mode). Recovery mounts the data partition, sees no `/system/packages`, leaves it mounted, and claims `"R5 Operating System was not found on this computer's disk."`
- **Proposed fix:** Collect all candidate non-recovery BFS partitions on `bootDevice`, mount each read-only, re-fetch via `GetPartitionWithID()` + `GetVolume()` + `GetRootDirectory()`, check for `/system/packages`, and unmount any non-matching partition before trying the next.
- **Same mistake elsewhere in the stack:** `mountvolume.cpp:229, 502` also calls `partition->GetMountPoint()` directly after `partition->Mount()`.

---

### A10 — Medium — Recovery promises Erase works when no R5 volume is found, then always fails with `partition_id = -1`

- **Where (Verified in code):**
  - `distro/rest/src/apps/recovery/RecoveryWindow.cpp:468-472, 740-745, 1164-1179, 1299-1325`
- **What is wrong:** When `fVolume.InitCheck() != B_OK`, `_FillAdministrators()` shows `fVolumeNote` reading `"R5 Operating System was not found on this computer's disk. You can still erase the disk and install R5 again."` and leaves `fForgotLink` enabled. However, `_Erase()` calls `fWorker->StartR5Erase(fVolume.PartitionID())` with `fVolume.PartitionID() == -1`. `WorkerThread::_PerformR5Erase()` calls `fDDRoster.GetPartitionWithID(-1, ...)` and immediately fails with `B_ENTRY_NOT_FOUND`.
- **Failure scenario:** The main R5 partition was accidentally formatted or corrupted so `/system/packages` is missing. The user boots Recovery, sees the red note telling them they can still erase and reinstall R5, clicks the link, ticks the consent box, clicks `"Erase and install"`, and immediately hits `"That did not work — Something went wrong"`.
- **Proposed fix:** Either allow Recovery's Erase to target a non-recovery partition on the recovery disk (or re-create the R5 partition on the recovery disk while preserving EFI + Recovery), OR disable `fForgotLink` and update `fVolumeNote` to state honestly that the R5 partition could not be found and must be reinstalled from the installation media.
- **Same mistake elsewhere in the stack:** None.

---

### A11 — Medium — Switching language on `"Check and install"` leaves `Install` enabled with an empty password

- **Where (Verified in code):**
  - `distro/rest/src/apps/installer/InstallWindow.cpp:897-902` (`_UpdateNextButton`)
  - `distro/rest/src/apps/installer/InstallWindow.cpp:2265-2314` (`_SaveState`, `_RestoreState`)
- **What is wrong:** By design, `_SaveState()` omits the password when rebuilding the window in a new language (`_Rebuild()`). However, `_RestoreState()` returns directly to `kScreenOverview` with empty `fPasswordField`/`fConfirmField`, and `_UpdateNextButton()` for `kScreenOverview` does not check `_AccountIsValid()`. Thus `Install` remains enabled (or becomes enabled as soon as the backup box is ticked). Clicking `Install` → confirming `EraseAlert` → `_StartInstall()` sends an empty password to `WorkerThread`, which rejects it at `WorkerThread.cpp:1935` (`B_BAD_VALUE`, `diskChanged = false`).
- **Failure scenario:** The user reaches `"Check and install"`, changes the language in the top-right pill, ticks the backup box, confirms the erase alert, and sees `"R5 couldn't be installed — Error: Invalid argument while preparing the disk"` with no indication that the password was cleared. (No data is lost because `WorkerThread` validates before erasing.)
- **Proposed fix:** In `_RestoreState()`, if `screen == kScreenOverview`, step back to `kScreenAccount` (so the user re-enters their password as intended), and also add `&& _AccountIsValid()` to `case kScreenOverview:` in `_UpdateNextButton()`.
- **Same mistake elsewhere in the stack:** None.

---

### A12 — Medium — `DiskList::Scan()` crashes with SIGSEGV if `device.GetPath()` fails

- **Where (Verified in code):**
  - `distro/rest/src/apps/installer/DiskList.cpp:479-480, 499, 504` (`DiskList::Scan`)
- **What is wrong:** `device.GetPath(&path)` (`:480`) ignores its `status_t` return value. If `GetPath()` fails (e.g. a device disappearing during scan), `path.Path()` returns `NULL`. Line 483 passes `NULL` to `install_log("%s", ...)`, and line 504 calls `strstr(path.Path(), "/usb/")`, which dereferences `NULL` and crashes the installer.
- **Failure scenario:** A USB device is unplugged mid-scan while the installer is open on the Disk screen; `GetPath()` fails and the installer crashes.
- **Proposed fix:** Check `if (device.GetPath(&path) != B_OK || path.Path() == NULL) continue;` immediately after line 480.
- **Same mistake elsewhere in the stack:** `distro/rest/src/apps/installer/SystemCheckTool.cpp:200-201` (`device.GetPath(&path); if (only != NULL && strcmp(path.Path(), only) != 0)`) and `WorkerThread.cpp:978-979` (`device.GetPath(&path); install_log(..., path.Path(), ...)`) also ignore `GetPath()` return values.

---

### A13 — Medium — Recovery `shadow` file is created with default umask (`0644`) before `SetPermissions(0600)`

- **Where (Verified in code):**
  - `distro/rest/src/apps/installer/WorkerThread.cpp:2083-2104, 2230` (`r5_write_text_file`, `r5_reset_recovery_accounts`)
- **What is wrong:** `r5_write_text_file()` creates `system/settings/etc/shadow` via `BFile(path, B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE)` (inheriting default umask `0644`, following symlinks, non-atomic) and only calls `target.SetPermissions(0600)` after writing the file. By contrast, `r5_admin_replace_file()` (`R5Admin.cpp:1000-1051`) already exists and creates the temp file with `O_CREAT | O_EXCL | O_NOFOLLOW` and `mode & 0777`, calls `fsync()`, and atomically renames it.
- **Failure scenario:** During `_SetUpRecovery()`, `shadow` briefly exists with `0644` permissions (and if `SetPermissions()` fails or power is cut mid-write, a world-readable or truncated `shadow` is left on the recovery partition).
- **Proposed fix:** Replace `r5_write_text_file()` with `r5_admin_replace_file()` (after creating the parent directory), matching `SudoServer.cpp`.
- **Same mistake elsewhere in the stack:** `r5_write_text_file()` is also called for `passwd`, `group`, `services`, and `r5-recovery` at `WorkerThread.cpp:2181, 2202, 2294, 2301`.

---

### A14 — Medium — `Copy files` tells user to remove mounted USB disk, and `skipUsers` misses leftover `home/users`

- **Where (Verified in code):**
  - `distro/rest/src/apps/recovery/RecoveryWindow.cpp:1531-1534` (`kMsgRecoveryCopyDone`)
  - `distro/rest/src/apps/recovery/RecoveryWindow.cpp:868-875, 1273-1279` (`_FillHomes`, `_Copy`)
- **What is wrong:**
  1. When `Copy files` finishes, `RecoveryWindow` calls `sync()` and displays `"You can take out the USB disk"` without unmounting the volume. Pulling a mounted FAT32 volume leaves the dirty bit set and can lose buffered metadata or leave stale state in `mount_server`.
  2. In `_FillHomes()` and `_Copy()`, `skipUsers` is set to `true` only if *another* `HomeOwner` in `passwd` starts with `<owner->home>/users`. If the system has only one account (or other accounts were deleted leaving `/boot/home/users/guest` or leftover folders), `skipUsers` is `false`, so `home/users` is copied into the administrator's backup folder.
- **Failure scenario:** (1) User removes the USB disk as instructed without unmounting; Windows/Linux flags the FAT32 stick as dirty. (2) Leftover files in `/boot/home/users` are unexpectedly included in the administrator's backup.
- **Proposed fix:**
  1. Unmount the target volume (via `BPartition::Unmount()` or `fs_unmount_volume()`) after `sync()` before showing `"You can take out the USB disk"`, and if unmount fails (`B_BUSY`), say so instead.
  2. Always set `skipUsers = (owner->home == BString(fVolume.Path()) << "/home")`, matching the layout invariant in `docs/MULTIUSER.md`.
- **Same mistake elsewhere in the stack:** None.

---

### A15 — Low — Empty Roll back screen has no explanation, and `AutoMounter` alert names Haiku instead of R5

- **Where (Verified in code):**
  - `distro/rest/src/apps/recovery/RecoveryWindow.cpp:580-594, 776-792, 1011-1015` (`_BuildRollBack`, `_FillStates`, `_Show`)
  - `distro/smb/src/servers/mount/AutoMounter.cpp:1458-1462` (`_SuggestMountFlags`)
- **What is wrong:**
  1. On a fresh install, `system/packages/administrative` has no `state_*` folders. `_FillStates()` adds 0 cards and `_Show(kPageRollBack)` disables `"Roll back"`, leaving a blank panel with no message explaining why (unlike `_BuildCopy()` which shows `fNoTargetLabel`).
  2. `AutoMounter.cpp:1459-1462` still shows `"because of bugs in Haiku."` in its mount warning alert (violating `AGENTS.md` Name rule).
- **Failure scenario:** A user opens `"Roll back updates"` on a freshly installed R5 and sees an empty white space and a gray button with no explanation. When plugging a non-BFS USB drive into a desktop/recovery session, the mount warning alert mentions Haiku instead of R5.
- **Proposed fix:** Add an empty-state label to `_BuildRollBack()` (e.g. `"There are no earlier system states to roll back to yet."`) shown when `fStates.IsEmpty()`, and update `AutoMounter.cpp:1462` to say `"R5"` instead of `"Haiku"`.
- **Same mistake elsewhere in the stack:** `distro/kernel/src/system/boot/loader/menu.cpp:1529, 1756, 1780` also still contain upstream Haiku help strings (`"Haiku CD-ROM"`, `"previous Haiku session"`).

---

### A16 — Low — Minor resource leaks, races, and `HomeLock` execute-bit stripping

- **Where (Verified in code):**
  - `distro/rest/src/apps/recovery/RecoveryWindow.cpp:880-884, 1306-1315`
  - `distro/rest/src/apps/installer/InstallWindow.cpp:2008-2027`
  - `distro/kernel/src/system/boot/loader/menu.cpp:1316-1361, 1940`
  - `distro/users/HomeLock.cpp:48-50`
- **What is wrong:**
  1. `RecoveryWindow::_Erase()` leaks `fCancelSemaphore` if `new WorkerThread` returns `NULL` (`:1311-1315`); `_FillHomes()` leaks `thread` if `spawn_thread` succeeds and `resume_thread` fails (`:880-884`).
  2. `InstallWindow::_AskToStop()` (`:2008-2027`) blocks on `alert->Go()` while `MSG_INSTALL_FINISHED` can already be queued in the window's port; confirming `"Stop"` after the worker finished still transitions to `"R5 Operating System is installed"`.
  3. In `menu.cpp:1316-1361` (`mount_recovery_partition`), if the recovery partition on `bootDevice` is damaged and fails `Mount()`, it returns `NULL` without trying a fallback recovery partition; also, `"Rescan volumes"` does not re-evaluate whether the `"R5 Operating System, recovery…"` item should be enabled (`:1940`).
  4. `HomeLock.cpp:48-50` (`lock_entry_at`) forces mode `0600` on every regular file directly under `/boot/home`, stripping `+x` from any executable script stored in `~/`.
- **Failure scenario:** An executable script placed in `~/` stops being executable after a reboot.
- **Proposed fix:** Clean up `fCancelSemaphore`/failed threads properly; ignore `MSG_INSTALL_FINISHED` if `fCancelSemaphore < 0` after stop confirmation; preserve owner execute bit `(st.st_mode & 0700) & ~0077` (or `0600 | (st.st_mode & 0100)`) in `HomeLock.cpp:48`.

---

## Earlier reviews checked on `origin/main` (`640f18142e`)

### 1. `docs/reviews/INSTALLER-5000-2026-12.md` (10 findings)

| # | Finding | Status on `origin/main` | Evidence |
|---|---|---|---|
| 1 | `r5_copy_file_data` short write / `BOOTX64_old.EFI` clobber | **Fixed** | `WorkerThread.cpp:1696-1706` loops on short writes; `:1868-1906` uses free `_oldN` / `_r5prev` with `clobber = false` and restores on failure |
| 2 | Unmounted Windows partition in partition mode | **Fixed** | `WorkerThread.cpp:1204-1224` mounts ESP read-only before writing and checks `install_esp_has_other_system()` |
| 3 | `fBackupTick` not cleared on target/mode change | **Fixed** | `InstallWindow.cpp:925, 948, 991, 2416, 2431, 2449` call `_ClearBackupTick()` |
| 4 | Unwiped password in `SudoServer` / `r5_admin_send` | **Fixed** | `SudoServer.cpp:517` uses `WipeMessageField`; `R5Admin.cpp:329-331` wipes both `buffer` and `copy` |
| 5 | `kMsgSudoInstallAccount` accepted `r5_admin_sender_elevated` | **Fixed** | `SudoServer.cpp:826` requires `sender.uid == 0` |
| 6 | `_MountPartition` unmount on error / `B_FORCE_UNMOUNT` | **Fixed** | `WorkerThread.cpp:1455, 1468, 1488` unmount on error; `:1509-1516` and `:1264-1268` use `B_FORCE_UNMOUNT` on `B_BUSY` |
| 7 | Duplicate `CHANGELOG.md` header/archive block | **Fixed** | `CHANGELOG.md:1-3` has single header and single `changelog-archive: begin` |
| 8 | `AccountDialogs.cpp` divergent name/login validation | **Fixed** | `AccountDialogs.cpp:401, 1104-1105` use `r5_admin_valid_real_name()` and `r5_admin_check_login_name()` |
| 9 | R5Book/LIBR5/R5Admin.h doc & layout nits | **Partially NOT fixed** | `admin-kit.html:226` and `r5book.js:467` are fixed, **but `docs/LIBR5.md:848` still has a blank line splitting the `libr5admin` table** (and `R5Admin.h:239-262` retains its order, which is now ABI-fixed) |
| 10 | `BChoiceCard::Draw()` text truncation and bar rounding | **Fixed** | `ChoiceCard.cpp:603, 690, 693` truncate; `:746-748` clamp `usedWidth` to `width - systemWidth` |

### 2. `docs/reviews/INSTALLER-5000-REVIEW.md` (22 findings)

| # | Finding | Status on `origin/main` | Evidence |
|---|---|---|---|
| 1 | Non-root install fails after erasing disk | **Fixed** (by design change) | Installer is root-only (`InstallWindow.cpp:734, 895`, `WorkerThread.cpp:1924`) |
| 2 | UI vs `sudo_server` account validation mismatch | **Fixed** | Both use `r5_admin_valid_login_name()` / `r5_admin_valid_real_name()` |
| 3 | `_PreparePartition` missing re-checks / post-validate size | **Fixed** | `WorkerThread.cpp:1249` calls `install_partition_usable()`; `r5_create_partition()` checks `validatedSize < minimum` (`:769`) |
| 4 | `kMsgSudoInstallAccount` intermediate symlinks | **Fixed** | `SudoServer.cpp:554` uses `r5_admin_open_nofollow()` |
| 5 | `InstallPulse` `B_CONSTANT_ALPHA` black square | **Fixed** | `InstallViews.cpp:568-581, 646` scales per-pixel alpha in `fFaded` |
| 6 | `InstallStepLine` / `InstallProgress` white strips | **Fixed** | `InstallViews.cpp:401, 1280-1283` adopt parent colors / transparent on glass |
| 7 | `BAccentButton` `B_FONTS_UPDATED` wipes `SetDestructive` | **Fixed** | `AccentButton.cpp:74, 85-88, 115` zeroes `_reserved` only in constructors and archives `"r5:destructive"` |
| 8 | Clicking Stop doesn't stop non-copy stages | **Fixed** | `WorkerThread.cpp:1959, 1975, 2028, 2035, 2042, 2052` check `_R5Canceled()` between stages |
| 9 | `DiskList::Scan()` doesn't fail closed when `/boot` unknown | **Fixed** | `DiskList.cpp:466-472` returns `B_ENTRY_NOT_FOUND` with empty `fDisks` |
| 10 | `B_DEVICE_UPDATE` race with `EraseAlert` | **Fixed** | `InstallWindow.cpp:1891-1895, 1946-1966` binds target IDs into `kMsgEraseConfirmed` and verifies in `_StartInstall()` |
| 11 | Re-implemented `BCard`/`BStatusBar`/`BTextView`/overview | **Fixed** | Uses `BCard`, `BStatusBar` (`InstallProgress`), `BTextView` (`InstallText`), `BGridLayout` + `InstallLink` |
| 12 | `BChoiceCard` dead icon dimming & font/color updates | **Fixed** | `ChoiceCard.cpp:840-843` handles `B_COLORS_UPDATED` / `B_FONTS_UPDATED` |
| 13 | Glass-breaking opaque `FillRect` in `BChoiceCard`/`BNote` | **Fixed** | `BChoiceCard` and `BNote` no longer paint opaque corner fills |
| 14 | Missing R5Book updates for new `libr5ui` APIs | **Fixed** | `docs/r5book/appearance-cards.html:304`, `r5book.js:461-462` updated |
| 15 | `EraseAlert` non-wrapping checkbox & rounded `BAccentButton` | **Fixed** | `EraseAlert.cpp:78-91` uses `InstallText` with `SetToggle`; `AccentButton.cpp:128` checks `r5ui_modern_controls()` |
| 16 | Default button not set on non-overview screens | **Fixed** | `InstallWindow.cpp:857-867` sets `MakeDefault(true)` on every screen with a primary action |
| 17 | Unwiped passwords in `InstallWindow` / `WorkerThread` | **Fixed** | `InstallWindow.cpp:1991, 2140-2141`, `WorkerThread.cpp:409, 852, 1632` use `WipeMessageField` |
| 18 | Mounted EFI / BFS partitions never unmounted | **Fixed** | `WorkerThread.cpp:1805-1806, 1989` unmount EFI and BFS |
| 19 | Free-space `"0 KB"` card | **Fixed** | `DiskList.cpp:670-673` aligns before checking `kSmallestFreeSpace` |
| 20 | `BNote::Draw()` decodes `dialog-error` every paint | **Fixed** | `Note.cpp:67-89` caches the decoded bitmap per size |
| 21 | `InstallHeader` / `InstallWindow` ignore font/color updates | **Fixed** | `InstallViews.cpp:340-343` and `InstallLabel` handle `B_COLORS_UPDATED` / `B_FONTS_UPDATED` |
| 22 | `InstallLog` non-root permission errors | **Fixed** | `InstallLog.cpp:42-48` uses per-uid log filename for non-root |

### 3. `docs/reviews/SECURITY-AUDIT-INSTALLER-2026-12.md` (14 findings)

| # | Severity | Finding | Status on `origin/main` | Evidence |
|---|---|---|---|---|
| C1 | Critical | Raw disks & DDM open to every account | **Fixed** | `distro/kernel/src/system/kernel/device_manager/devfs.cpp` & `disk_device_manager/ddm_userland_interface.cpp` enforce `0600 root` and `geteuid() == 0` |
| H1 | High | Live-medium marker in every image | **Fixed** | Moved to `distro/image/r5_late_live_medium` (anyboot profile only); `BootPrompt.cpp:294-335` skips welcome on installed systems |
| H2 | High | Installed disk gets whole Try R5 session | **Fixed** | `WorkerThread.cpp:146-207, 267-286` filters session files, empty folders, `/boot/home/users`, and live home files |
| M1 | Medium | Elevated desktop app can rewrite EFI boot list | **Fixed** | `SudoServer.cpp:857` restricts all three EFI calls to `sender.uid == 0` |
| M2 | Medium | `r5_admin_send()` didn't check service `uid == 0` | **Fixed** | `R5Admin.cpp:300-305` checks `serviceTeam.uid == 0`; `r5_admin_sender_allowed()` uses `team_in_grant_file()` with owner/mode checks |
| M3 | Medium | `NtfsResize`: mount race between checks and `ntfsresize` | **NOT FIXED** | `distro/rest/src/apps/installer/NtfsResize.cpp:382-391` still only checks `IsMounted()` without suspending `mount_server` or holding an exclusive lock (currently unwired in UI) |
| M4 | Medium | Only NTFS read-only on live medium | **Fixed** | `AutoMounter.cpp:202-205` and `drivesetup/MainWindow.cpp:182` use `r5_is_windows_volume()` (covers NTFS, FAT, exFAT, ESP on Windows disks) |
| L1 | Low | `InstallLog` opens fixed path in temp dir with `fopen("a")`, follows links, unfiltered names | **NOT FIXED** | `distro/rest/src/apps/installer/InstallLog.cpp:40-43, 67, 111` still uses `fopen(log_path(), "a")` in `B_SYSTEM_TEMP_DIRECTORY` without `O_NOFOLLOW`, `0600`, or control-char filtering |
| L2 | Low | Password copies not wiped (`PasswordControl`, kernel port) | **Fixed** | `PasswordControl.cpp:316-326` uses `BSecureBuffer`; `distro/kernel/src/system/kernel/port.cpp` zeroes port buffers on free |
| L3 | Low | `SystemCheck` shifts by untrusted amounts (UB) | **NOT FIXED** | `distro/storage/SystemCheck.cpp:156-161` still computes `1U << (256 - sectorsByte)` and `1U << -recordByte` before bounds checks |
| L4 | Low | `EfiBootEntry` `order_bytes` ignores `Append()`, no GPT CRC, reuses foreign entries | **NOT FIXED** | `distro/sudo/EfiBootEntry.cpp:522` still ignores `Append()`, `:624-630` still reuses any entry matching the device path regardless of description, and primary GPT is read without CRC |
| L5 | Low | Login name may equal existing group name (`wheel`, `users`, `party`) | **NOT FIXED** | `distro/admin/R5Admin.cpp:1143-1144` still only reserves `root sshd ftp nobody guest shared admin user` |
| L6 | Low | Failed account step leaves admin with empty shadow password | **NOT FIXED** | `WorkerThread.cpp:2021-2039` still copies the image's empty-password `shadow` before `_CreateAccount()` and does not lock or clean up on failure |
| L7 | Low | Root runs shell commands via `system()` for finish steps | **NOT FIXED** | `WorkerThread.cpp:455-494` still runs `makebootable`, `mkdir -p`, `echo >`, `rm -f` through `system()` with `PATH` lookup |

**Summary of unfixed earlier findings:** 1 doc nit from PR #5000 (`docs/LIBR5.md:848`) + 7 findings from `SECURITY-AUDIT-INSTALLER-2026-12.md` (**M3, L1, L3, L4, L5, L6, L7**).

---

## Answers to the three QEMU observations (9 Dec, build w34)

### 1. Roll back shows an empty list and a gray button on a fresh install, with no line that explains why

- **Cause (Verified in code):** `RecoveryWindow::_BuildRollBack()` (`distro/rest/src/apps/recovery/RecoveryWindow.cpp:580-594`) creates only `fStateCards` and the bottom note (`"R5 starts in the chosen state..."`), with no empty-state label. `_FillStates()` (`:776-792`) scans `<mainRoot>/system/packages/administrative/state_*`. On a fresh install, no updates have occurred yet so there are zero `state_*` directories. `_Show(kPageRollBack)` (`:1011-1015`) sets `fNextButton->SetEnabled(_ChosenCard(fStateCards) != NULL)` (`false`), leaving a blank space and a disabled button. Tracked as **A15**.

### 2. Copy files did not list a FAT32 USB disk plugged in while recovery ran; `mountvolume -l` did not list it either, although the kernel published `disk/usb/1/0/raw`

- **Two verified causes in R5 code + two suspected kernel/driver causes:**
  1. **Verified in code (A6 — `AutoMounter.cpp:399, 415` and `RecoveryVolumes.cpp:423`):** Both `mount_server` in recovery mode (`!partition->Device()->IsRemovableMedia()`) and `recovery_copy_targets()` (`!volume.IsRemovable()`) require the removable-media bit (`RMB=1`) and do **not** check `/dev/disk/usb/`. A QEMU `usb-storage` disk without `removable=on` (and many real USB HDDs/SSDs) has `RMB=0`, so `mount_server` refuses to auto-mount it in Recovery, and `Copy files` would refuse to list it even if mounted by hand.
  2. **Verified in code (`AutoMounter.cpp:1446-1479`):** Even when `IsRemovableMedia()` is true, `AutoMounter::_SuggestMountFlags()` asks `"Mount read/write"` vs `"Mount read-only"` for non-BFS (FAT32) volumes (or defaults to `B_MOUNT_READ_ONLY` if `InitGUIContext()` fails); any read-only mount is skipped by `RecoveryVolumes.cpp:423`.
  3. **Why `mountvolume -l` also did not list `disk/usb/1/0/raw`:** `mountvolume -l` (`distro/rest/src/bin/mountvolume.cpp:433, 568`) calls `deviceList.VisitEachMountablePartition()`, which **only prints partitions where `ContainsFileSystem()` is true** (it omits raw devices with no recognized filesystem/partition table; `mountvolume -lh` lists all).
     - **Suspected cause (a):** In `haiku/src/system/kernel/disk_device_manager/KDiskDeviceManager.cpp:166-184`, hot-plugged devices under newly created `/dev/disk/usb/1/0/` directories rely on `DeviceWatcher` receiving `B_ENTRY_CREATED` for each intermediate directory and calling `add_node_listener()` before `raw` is published; if `DeviceWatcher` missed the new directory or `CreateDevice()` was not triggered, `KDiskDeviceManager` never scanned `disk/usb/1/0/raw`.
     - **Suspected cause (b):** The `dos` (FAT) disk system failed to identify the FAT32 layout on `disk/usb/1/0/raw` (e.g. unpartitioned superfloppy or sector-size mismatch). Running `mountvolume -lh` and checking `syslog` for `KDiskDeviceManager` in QEMU will immediately distinguish (a) from (b).

### 3. A file in the administrator's home (`~/t2`, made in Terminal) was `rw-r--r--` before a restart and `rw-------` after it

- **Cause (Verified in code):** `lock_private_homes()` in `distro/users/HomeLock.cpp:89-96`, called at every boot in `LoginApp::ReadyToRun()` (`distro/login/LoginApp.cpp:589`) and during account operations (`AccountAdmin.cpp:653, 1372, 1521`). It iterates over every direct child of `/boot/home` (except `.`, `..`, `users`, and `Shared`) and runs `lock_entry_at(..., 0700, 0600, ...)` via `openat(..., O_NOFOLLOW)` + `fchmod()`.
- **Is it intended?** **Yes.** As documented in `HomeLock.cpp:6-13` and `docs/MULTIUSER.md:121`, `/boot/home` itself must be `0755` so other accounts can traverse into `/boot/home/users/<name>` and `/boot/home/Shared`. Without `lock_private_homes()`, any file created directly in `/boot/home` with default umask (`0644`) would be world-readable by every standard user and guest.
- **Unintended side effect found (A16):** `HomeLock.cpp:48-50` unconditionally sets `0600` on regular files, stripping the owner execute bit (`+x`) from any script placed directly in `/boot/home`. It should preserve `(st.st_mode & 0100)` (`0600 | (st.st_mode & 0100)`).

---

## Recommended tests to prove the critical and high fixes

1. **A1 (QEMU, 2 disks):** Attach Disk 1 (GPT with EFI + corrupted/deleted R5 + R5 Recovery) and Disk 2 (valid R5/Haiku BFS disk). Boot Recovery from Disk 1. Confirm Recovery reports no R5 volume on Disk 1, does **not** mount Disk 2, and refuses to erase Disk 2.
2. **A2 (QEMU, edge-size disk):** Attach a disk whose exact size equals `fMinimumSize + 14 GiB` (and another 4 MiB larger). Confirm the exact-size disk is rejected *before* any partition deletion (or fits cleanly if overhead is reserved), and test partition mode with an unaligned partition at the minimum boundary.
3. **A3 (QEMU, damaged R5):** Wipe the first 1 MiB of the main R5 BFS partition while leaving `R5 Recovery` intact, then reboot without pressing Space/Esc. Confirm the loader does **not** mount `R5 Recovery` read-write; verify `mount` / `syslog` shows `bfs:write_overlay` with `read-only` and swap disabled if recovery boots.
4. **A4 (QEMU, hostile volume):** On a test R5 volume, add a `passwd` entry with `home = /boot/home/users/../../system/settings/etc` and `realName = ../../escape`, plus a symlink at `home/config/settings/Locale settings`. Boot Recovery and verify neither `RecoveryApp` nor `Copy files` follows the symlink or traverses outside the home/backup folder.
5. **A5 & A6 (QEMU, FAT32 USB hot-plug):** Boot Recovery, hot-plug a FAT32 `usb-storage` disk (both with and without `removable=on`). Verify `mount_server` mounts it read-write without prompting, `Copy files` lists it, copies a home containing symlinks without aborting, and unmounts it before telling the user it is safe to remove.
6. **A7 (QEMU, DriveSetup & `mount_server`):** In normal R5, run DriveSetup → `Partition → Mount all` and confirm `R5 Recovery` is not mounted; even if mounted manually once and rebooted, confirm `MountArchivedVisitor` does not auto-mount it.

---

## Scope file inventory

Every file in scope was read directly on `origin/main` (`640f18142e`):

### Installer (`distro/rest/src/apps/installer/`)
- `distro/rest/src/apps/installer/DiskList.h` — read
- `distro/rest/src/apps/installer/DiskList.cpp` — read
- `distro/rest/src/apps/installer/EraseAlert.h` — read
- `distro/rest/src/apps/installer/EraseAlert.cpp` — read
- `distro/rest/src/apps/installer/Installer.rdef` — read
- `distro/rest/src/apps/installer/InstallerApp.h` — read
- `distro/rest/src/apps/installer/InstallerApp.cpp` — read
- `distro/rest/src/apps/installer/InstallerDefs.h` — read
- `distro/rest/src/apps/installer/InstallLog.h` — read
- `distro/rest/src/apps/installer/InstallLog.cpp` — read
- `distro/rest/src/apps/installer/InstallViews.h` — read
- `distro/rest/src/apps/installer/InstallViews.cpp` — read
- `distro/rest/src/apps/installer/InstallWindow.h` — read
- `distro/rest/src/apps/installer/InstallWindow.cpp` — read
- `distro/rest/src/apps/installer/Jamfile` — read
- `distro/rest/src/apps/installer/NtfsResize.h` — read
- `distro/rest/src/apps/installer/NtfsResize.cpp` — read
- `distro/rest/src/apps/installer/ProgressReporter.cpp` — read
- `distro/rest/src/apps/installer/SystemCheckTool.cpp` — read
- `distro/rest/src/apps/installer/WorkerThread.h` — read
- `distro/rest/src/apps/installer/WorkerThread.cpp` — read
- `distro/rest/data/launch/r5-installer` — read
- `distro/desktop/src/apps/deskbar/InstallerItems.h` — read
- `distro/desktop/src/apps/deskbar/InstallerItems.cpp` — read
- `distro/desktop/headers/private/interface/R5InstallerDeskbar.h` — read

### Recovery (`distro/rest/src/apps/recovery/` & header)
- `distro/rest/src/apps/recovery/Jamfile` — read
- `distro/rest/src/apps/recovery/Recovery.rdef` — read
- `distro/rest/src/apps/recovery/RecoveryActions.h` — read
- `distro/rest/src/apps/recovery/RecoveryActions.cpp` — read
- `distro/rest/src/apps/recovery/RecoveryApp.cpp` — read
- `distro/rest/src/apps/recovery/RecoveryHomeIcon.rdef` — read
- `distro/rest/src/apps/recovery/RecoveryHomeIcon.rdef.license` — read
- `distro/rest/src/apps/recovery/RecoveryVolumes.h` — read
- `distro/rest/src/apps/recovery/RecoveryVolumes.cpp` — read
- `distro/rest/src/apps/recovery/RecoveryWindow.h` — read
- `distro/rest/src/apps/recovery/RecoveryWindow.cpp` — read
- `distro/kernel/headers/private/storage/R5RecoveryPartition.h` — read

### Boot path
- `distro/kernel/src/system/boot/loader/menu.cpp` — read
- `distro/kernel/src/system/kernel/fs/vfs_boot.cpp` — read
- `distro/kernel/src/add-ons/kernel/partitioning_systems/gpt/gpt_known_guids.h` — read

### Special recovery and live-medium handlers
- `distro/admin/R5Admin.h` — read
- `distro/admin/R5Admin.cpp` — read
- `distro/users/AccountAdmin.h` — read
- `distro/users/AccountAdmin.cpp` (recovery/live-medium/first-password/home-lock sections) — read
- `distro/login/LoginApp.cpp` (recovery/live-medium/home-lock sections) — read
- `distro/login/LoginView.cpp` (recovery/live-medium sections) — read
- `distro/smb/src/servers/mount/AutoMounter.cpp` — read
- `distro/rest/src/bin/mountvolume.cpp` — read
- `distro/desktop/src/kits/tracker/MountMenu.cpp` — read
- `distro/rest/src/apps/drivesetup/Jamfile` — read
- `distro/rest/src/apps/drivesetup/PartitionList.h` — read
- `distro/rest/src/apps/drivesetup/PartitionList.cpp` (recovery lock sections) — read
- `distro/rest/src/apps/drivesetup/MainWindow.cpp` (recovery lock, mount, elevation sections) — read
- `distro/rest/src/apps/drivesetup/CreateParametersPanel.cpp` (R5 snippet) — read
- `distro/rest/src/apps/drivesetup/Support.cpp` (R5 snippets) — read
- `distro/rest/src/apps/firstbootprompt/BootPrompt.cpp` — read
- `distro/image/r5_late_image` — read
- `distro/image/r5_late_live_medium` — read

### Background docs and follow-out files checked
- `docs/design/INSTALLER.md`, `docs/MULTIUSER.md`, `docs/LIBR5.md` — read
- `docs/reviews/INSTALLER-5000-2026-12.md`, `docs/reviews/INSTALLER-5000-REVIEW.md`, `docs/reviews/SECURITY-AUDIT-INSTALLER-2026-12.md` — read
- Follow-out files inspected for findings/verification: `distro/rest/data/launch/user`, `distro/users/HomeLock.cpp`, `distro/security/PasswordHash.cpp`, `distro/storage/SystemCheck.cpp`, `distro/sudo/SudoServer.cpp`, `distro/sudo/EfiBootEntry.cpp`, `distro/ui/ChoiceCard.cpp`, `distro/ui/AccentButton.cpp`, `distro/ui/Note.cpp`, `distro/ui/PasswordControl.cpp`, `distro/settings/AccountDialogs.cpp`, `distro/kernel/src/system/boot/loader/vfs.cpp`, `distro/kernel/src/system/boot/loader/main.cpp`, `distro/kernel/src/system/kernel/device_manager/devfs.cpp`, `haiku/src/apps/installer/CopyEngine.cpp`, `haiku/src/system/kernel/disk_device_manager/KDiskDeviceManager.cpp`, `haiku/src/system/kernel/vm/VMAnonymousCache.cpp`, `haiku/src/add-ons/kernel/file_systems/layers/write_overlay/write_overlay.cpp`.
