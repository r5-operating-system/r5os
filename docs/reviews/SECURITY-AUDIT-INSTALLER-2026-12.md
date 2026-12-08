<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Security audit of the installer (December 2026)

Independent review of the R5 installer and what it relies on, on `origin/main`
at `edc015d666` (8 Dec 2026), plus the open pull requests #5034 and #5022
(marked **not on main yet**). Review only: no code was changed. Every finding
below was read in the source; none was reproduced in a run (see "Not checked").

Scope: `distro/rest/src/apps/installer/`, the finish steps in
`WorkerThread.cpp`, FirstBootPrompt (`distro/rest/src/apps/firstbootprompt/`),
Login's live-medium paths, `libr5admin` (`distro/admin/R5Admin.cpp`),
`sudo_server` (`distro/sudo/`), the `efi_vars` driver and the EFI runtime
module (`distro/kernel/src/add-ons/kernel/generic/efi/`), the EFI loader's
"own disk first" change (`distro/kernel/src/system/boot/platform/efi/`), the
image script `distro/image/r5_late_image`, the launch files, and the kernel
paths the installer's guards depend on (VFS, devfs, disk device manager, read
from the Haiku tree with `git show HEAD:haiku/...`).

## Summary

| # | Severity | Finding |
|---|----------|---------|
| C1 | critical | Any account can read and write raw disks and repartition them: devfs and the disk device manager check no uid |
| H1 | high | The live-medium marker is in every image and switches on root-without-password behaviour |
| H2 | high | The installed disk gets the whole Try R5 session: homes, extra accounts, grants, logs |
| M1 | medium | Any elevated desktop program may rewrite the firmware boot list, not only the installer |
| M2 | medium | `r5_admin_send()` does not check that the service it trusts runs as uid 0 |
| M3 | medium | #5022 (not on main): nothing stops a mount between the Windows checks and ntfsresize |
| M4 | medium | #5034 (not on main): only NTFS is read-only on the medium; Windows' FAT volumes are not |
| L1 | low | The installer log is opened by root through a fixed name, following links, with volume names unfiltered |
| L2 | low | Copies of the password are not wiped (text control, kernel port buffer) |
| L3 | low | SystemCheck's NTFS parser shifts by untrusted amounts (undefined behaviour) |
| L4 | low | Boot entry: silent BootOrder truncation, primary GPT read without CRC, reuse of foreign entries |
| L5 | low | A login name may equal an existing group name |
| L6 | low | A failure in the account step leaves a disk whose administrator has no password |
| L7 | low | Root runs shell commands through `system()` for the finish steps |
| I1–I6 | info | Root programs read the live home; good patterns worth keeping; loader fallback; erase guard |

Top three for the lead: **C1** (kernel, Haiku inheritance, undermines every
guard and every home mode on an installed system), **H1** (every QEMU and
VirtualBox image is "the live medium": root welcome screen on each boot,
empty password accepted), **H2** (what a tester did on the stick lands on the
installed machine, including accounts and passwords).

---

## C1 — critical — raw disks and partitioning are open to every account

**Where**

- `haiku/src/system/kernel/device_manager/devfs.cpp:1117` `devfs_open()`: no
  permission check. Device nodes are published `S_IFCHR | 0644`
  (`devfs.cpp:777`), but devfs has no `access` hook (`NULL` in its
  `fs_vnode_ops`) and `open_vnode()` in `distro/kernel/src/system/kernel/fs/vfs.cpp:5464`
  only calls `check_open_mode()` (flag sanity, `vfs.cpp` just above), then the
  file system's `open`. For devfs that means any uid may open any device
  node, including `/dev/disk/.../raw`, with `O_RDWR`.
- The disk drivers do not check either (`grep geteuid` over
  `distro/kernel/src/add-ons/kernel/drivers/disk/` finds nothing; only
  `efi_vars`, some Bluetooth drivers and file-system ioctls check).
- `haiku/src/system/kernel/disk_device_manager/ddm_userland_interface.cpp`:
  `_user_initialize_partition()` (line 1109), `_user_delete_child_partition()`
  (1333), `_user_create_child_partition()` (1263), `_user_set_partition_type()`
  (902), `_user_resize_partition()` (643), `_user_register_file_device()`
  (404) and the others have no uid check. R5 has no copy of this file in
  `distro/` and no apply script touches it. By contrast `_user_mount()` and
  `_user_unmount()` do check (`vfs.cpp:9017`, `9088`).

**Scenario.** A standard account (or any program it runs) on an installed R5:

1. opens `/dev/disk/.../raw` read-only and reads the boot volume's BFS
   blocks: `/boot/system/settings/etc/shadow` (Argon2id hashes, offline
   cracking), and every other person's `0700` home;
2. opens it read-write and changes those blocks: a new shadow entry for the
   administrator, or `passwd` with uid 0, then signs in as root;
3. or simply runs DriveSetup (or the Storage Kit) and deletes or initializes
   the partitions of any disk, including the boot disk and a Windows disk.

So the installer's guards (the medium is never written, Windows and
BitLocker stay untouched, the account files are opened without links) are
only guards inside the installer. Any program can do the same writes
directly. `installer-check` (installed in `non-packaged/bin`) already works
for a standard account for the raw reads.

**Fix proposed.**
- devfs: give device nodes an owner, group and mode that are enforced:
  an `access` hook and a check in `devfs_open()` against the node's mode
  (as BFS does with `check_access()`), disk and partition nodes `0600 root`
  by default. Keep a short allow-list of nodes that must stay open to
  everyone (`/dev/null`, `/dev/zero`, `/dev/random`, `/dev/urandom`, `/dev/tty*`,
  `/dev/pt/*` with their own rules, input and audio nodes the desktop session
  needs, possibly given to the signed-in person as the mount_server already
  does for sticks).
- Disk device manager: every modifying `_user_*` call (initialize,
  uninitialize, create, delete, resize, move, set type, name, parameters,
  defragment, repair, register and unregister a file device) requires
  `geteuid() == 0`. The read calls may stay open.
- DriveSetup and the Storage Kit then go through the administrator prompt
  (a checked helper, as sudo_server does for the installer account).
- A copy of these Haiku files goes to `distro/kernel/...` with the R5 parts
  in SPDX snippets.
- Test in VirtualBox with a scratch disk: as a standard account,
  `dd if=/dev/disk/.../raw of=/dev/null count=1` and a write attempt must
  fail; DriveSetup must not commit.

**Same pattern elsewhere.** Every device node in R5 (input, audio, GPU render
node `/dev/gpu/radeon_hd/<n>`, `/dev/misc/*`, network devices) relies on the
driver to check the caller; only `efi_vars` does (it is the model: it checks
`geteuid()` at open and again on every ioctl). The GPU render node and audio
devices need a per-session owner rather than root only. This is inherited from
Haiku, which is single-user by design, and is the largest gap between the
multi-user claims in `docs/MULTIUSER.md` and the kernel.

---

## H1 — high — the live-medium marker is in every image and acts as a privilege switch

**Where**

- `distro/image/r5_late_image:41-46` writes `system/settings/r5-live-medium`
  into every image this script builds: the anyboot stick, but also the raw
  `r5-os.image` used for QEMU and VirtualBox (`docs/MULTIUSER.md` says those
  "count as Try R5"; `distro/bluetooth/tests/run-qemu-smoke.sh:127` has to
  delete the marker to get an installed-like system).
- What the marker turns on:
  - `distro/rest/data/launch/user:120-137`: the target `first_boot` on every
    start, i.e. the welcome screen as uid 0 with "Install R5": a root
    installer, and from it a root DriveSetup, with no question asked.
  - `distro/admin/R5Admin.cpp:763` and `:772` (`verify_password_once()`):
    an empty password is accepted for **every** account that has no shadow
    entry or an empty hash. That function serves Sign in, `sudo`
    (sudo_server) and the administrator prompt (`BAdminRequest`).
  - `distro/users/AccountAdmin.cpp:412`: `needs_first_password()` is false, so
    an account without a password is never asked to set one.
  - Login's memory-only key store (`LoginApp.cpp:1610`).
- `r5_is_live_medium()` (`R5Admin.cpp:1187`) checks owner and mode of the
  marker; the launch file only checks `file_exists`.

**Scenario.**
1. Someone uses the VirtualBox image as their R5 (the project itself tests
   multi-user there). Every start shows the welcome screen as root. Anyone
   at the console picks "Install R5", or opens DriveSetup from it, and erases
   any disk the VM sees, without a password.
2. On that same system the administrator `user` still has the image's empty
   shadow password (`r5_late_image:48-53`). A standard account opens the
   administrator prompt, picks `user`, leaves the password empty: elevated.
   `sudo` as `user` works with an empty password for any program that runs
   as `user`.
3. A standard account created in Users & Accounts on such a system without a
   password can sign in without one, forever.

On a real stick this is the intended "Try R5" behaviour; the problem is that
it is keyed to a file that every image carries and that survives as long as
the image is used.

**Fix proposed.**
- Write the marker only into the stick image (the anyboot build), not into
  the raw image; or better, derive "live medium" from how the system was
  started: the EFI and BIOS loaders know when they booted from the stick's
  El Torito / hybrid image and can pass a boot parameter, which the kernel
  exposes to `r5_is_live_medium()` (a file on a writable disk is a weak
  signal).
- Even on the medium: accept an empty password only for the image's own
  administrator `user` at Sign in, not in the administrator prompt for a
  standard account and not for accounts created during the session.
- The launch file condition should not be the only gate for a root
  installer: `InstallerApp` and `FirstBootPrompt` can check
  `r5_is_live_medium()` themselves and refuse otherwise.
- Document in `docs/MULTIUSER.md` that a raw image is "Try R5" with these
  properties, or stop calling it that.

**Same pattern elsewhere.** Search for `r5_is_live_medium()` callers
(`LoginView.cpp:1027`, `LoginApp.cpp:1616`, `BootPrompt.cpp:303`,
`AccountAdmin.cpp:412`, `R5Admin.cpp:763/772`, DriveSetup and mount_server in
#5034): each one is a behaviour the raw image also gets.

---

## H2 — high — the installed disk gets the whole Try R5 session

**Where**

- `WorkerThread::EntryFilter` (`WorkerThread.cpp:106-195`) copies the medium's
  `/boot` with a short deny-list: packages, sources, swap, shared memory,
  `syslog`, the SSH host keys, and `system/settings/r5-live-medium`.
  Everything else is copied as is (`_CopySystem()`, `WorkerThread.cpp:1196`).
- The `kPreserve` list (`WorkerThread.cpp:136-152`) only applies when the
  target already has account files, which never happens: both modes
  initialize a fresh BFS first. On a fresh target the medium's `passwd`,
  `group` and `shadow` are copied.
- `_CreateAccount()` / `install_account_in()` (`SudoServer.cpp:507-635` by the
  numbering in that file) only rewrites the account whose home is
  `/boot/home`; every other account line is kept.

**What a writable stick carries after a Try R5 session** (all copied):
- `/boot/home` of the live user: browser profile, mail and cloud sign-ins that
  apps wrote to disk (the key store itself is memory-only), shell history,
  `~/.ssh` keys and `known_hosts`, Desktop files, including "Installer log …"
  files saved there.
- `/boot/home/users/<name>` and the `passwd`/`shadow`/`group` lines of any
  account created on the stick, with its password hash, or with an empty one.
  An account made an administrator on the stick stays one on the new disk.
- `system/settings/r5-machine-unlock` (the administrator-prompt grants:
  `team N until <10 years>`, `AccountAdmin.cpp:2262-2266`), `r5-desktop-session`,
  `r5-desktop-sessions`, `r5-guest-enabled`, `r5-guest-uid`, `r5-home-owner`.
- `system/var/log/*` other than `syslog`, and `system/cache/tmp/`, which holds
  `r5-installer.log` while the copy runs.

**Scenario.**
1. A tester stick is passed around. Person A tried R5, signed in to mail, made
   a second administrator `test` without a password. Person B installs from
   that stick. B's machine now has A's mail data in B's home, and an
   administrator `test`: on the installed system `needs_first_password()` is
   true for it, so whoever reaches Sign in first chooses its password and is
   an administrator.
2. A stale grant line `team 1234 until …` is honoured on the installed system
   by `r5_admin_sender_elevated()` and `ServerApp.cpp:69` for whatever team
   gets id 1234 at the next start, until Login's first
   `refresh_machine_settings_access()` (`LoginApp.cpp:597`) rewrites the file.
   On the medium Login does not run before the welcome screen, so the file
   from an earlier session is live during the install (all root at that point,
   so only the installed-disk case matters).

**Fix proposed.** Build the new disk from a known baseline, not from the live
state:
- copy `system/` packages and the image's own settings, but take `/boot/home`,
  `passwd`, `group` and `shadow` from the pristine image defaults (the
  packaged skeleton, or a copy the image keeps under `system/data/`), then
  apply the installer's account;
- carry only an allow-list (Locale settings, Key_map, Wi-Fi networks, as
  `_CarrySettings()` already does on purpose);
- add the session and grant files, the guest files, `r5-home-owner`,
  `system/var/log/`, `system/var/run/`, `system/cache/tmp/` and the
  installer log to the deny-list in any case.
If carrying the person's Try R5 files is wanted, it is a choice on screen,
named, and limited to their own home.

**Same pattern elsewhere.** Any future "copy this system" path (backup,
cloning, the planned update over SSH) has the same need for an allow-list.

---

## M1 — medium — any elevated desktop program may rewrite the firmware boot list

**Where.** `SudoServer.cpp:785-811`: the two EFI
requests accept `r5_admin_sender_elevated(sender)`, i.e. uid 0 **or any team
with a Yes from the administrator prompt**. The only caller is the installer,
which runs as uid 0 (`WorkerThread.cpp:1480-1504`); the account request next
to it is already restricted to uid 0 for the same reason
(`SudoServer.cpp:757-768`).

**Scenario.** A program that once got a Yes (any Settings page add-on, any
app that asked with `BAdminRequest`) calls `r5_efi_add_boot_entry()` with any
EFI system partition and any loader path on it, or `r5_efi_set_boot_next()`
with any existing entry number (a PXE or USB entry of the firmware). The next
start runs that loader before R5: a persistence point below the OS that a
reinstall does not remove. A Yes is meant for a settings change, not for
this.

**Fix proposed.** Accept the two requests from uid 0 only, like
`kMsgSudoInstallAccount`, until a desktop feature needs them. When one does:
allow only `\EFI\BOOT\BOOTX64.EFI` (or an R5 folder), only on the disk R5
started from, and `BootNext` only for an entry whose description is
"R5 Operating System".

**Same pattern elsewhere.** Check every `r5_admin_sender_elevated()` handler
for actions with effects outside the running system (firmware, raw disks,
other volumes).

---

## M2 — medium — `r5_admin_send()` trusts a signature, not a uid 0 service

**Where.** `R5Admin.cpp:268-320`: the client asks `BMessenger(signature)` for
its admin port and checks that the port belongs to `service.Team()`. It does
not check that this team runs as uid 0.

**Scenario.** While `sudo_server` is not registered (before it starts, during
a restart by launch_daemon after a crash), a program of any account
registers `application/x-vnd.R5OS-sudo_server`, answers
`R5_ADMIN_PORT_REQUEST` with its own port and receives the next
`kMsgSudoRun` (which carries the caller's own password) or, on the medium,
`kMsgSudoInstallAccount` (the new administrator's password). Whether the
registrar refuses a second registration while the real service runs was not
checked; the window before it starts exists in any case.

**Fix proposed.** For system services `r5_admin_send()` checks
`get_team_info(service.Team()).uid == 0` (a flag, or a second function for
services that run as the person). Same for the reply path: the reply is only
read from the client's own port, which is already the case.

**Same pattern elsewhere.** Every `r5_admin_send()` caller (Login, print
server, package daemon, Bluetooth, Wi-Fi). Also `r5_admin_sender_allowed()`
(`R5Admin.cpp:346`) and `ServerApp.cpp:69` read the grant file without the
owner and mode check that `team_in_grant_file()` (`R5Admin.cpp:570`) makes.

---

## M3 — medium — #5022 (not on main): a mount can happen between the checks and ntfsresize

**Where.** `NtfsResize.cpp` on `claude/make-room-ntfsresize`,
`install_ntfs_shrink()`: the comment before step 5 says it itself:
`PrepareModifications()` does not mark the partition busy, so a mount still
goes through. Between `SystemCheck` (hibernation, BitLocker, journal), the
minimum-size run, the dry run and the real resize, minutes pass. The
mount_server mounts on a device update (and #5034 only makes that mount
read-only).

**Scenario.** SystemCheck's own read-only mount and unmount, or the person
opening the Windows volume in Tracker, triggers a mount while ntfsresize
writes: the file system driver reads a volume that is being moved under it,
and in the worst case writes metadata (if mounted read-write on an installed
system later using this code).

**Fix proposed.** Hold the partition for the whole run: ask the mount_server
to suspend automatic mounts (a message it honours from uid 0), or open the
partition device with an exclusive kernel claim, then run the checks and the
resize under that claim; repeat the hibernation check after the last mount
test. Shrink the GPT entry in the same step (today a follow-up), so the
table never claims space the file system no longer covers. Keep
ntfsresize's version pinned: it parses an untrusted volume as root.

---

## M4 — medium — #5034 (not on main): only NTFS is read-only on the medium

**Where.** `AutoMounter.cpp` on `claude/installer-done-readonly`,
`r5_read_only_on_live_medium()`: true only for disk system `ntfs`. DriveSetup's
change in the same PR has the same rule.

**Scenario.** On a hibernated or Fast Startup Windows, the Windows EFI
partition (FAT32) and FAT/exFAT data partitions are still mounted
read-write on the medium. A FAT read-write mount already writes the dirty
flag and FSInfo (the comment in `WorkerThread::_MountPartition()` says the
same). Writing to a volume that a hibernated Windows holds open can lose
Windows' data at its resume.

**Fix proposed.** On the medium, mount every partition of a disk that
SystemCheck says holds another system read-only (or every non-removable
volume), with the person able to choose read-write in DriveSetup.

---

## L1 — low — the installer log is opened by root through a fixed name

**Where.** `InstallLog.cpp` `install_log()`: `fopen(log_path(), "a")` as root
in `B_SYSTEM_TEMP_DIRECTORY` with the fixed name `r5-installer.log`; `fopen`
follows a symbolic link and creates with the default umask. The log lines
contain volume and partition names (`WorkerThread.cpp:523`, `Mount …`), which
come from the disks and are not filtered for new lines.

**Scenario.** If the temporary folder is writable by other accounts (its mode
was not checked), a link planted there makes the root installer append to
any file, with lines partly chosen through a volume name. On the medium the
live user is an administrator anyway; it matters wherever a root installer
runs next to other accounts (H1).

**Fix proposed.** `open(…, O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW |
O_CLOEXEC, 0600)` in a root-only folder (`/boot/system/var/log`), and replace
control characters in logged names. `install_log_save_copy()` copies to the
live home's Desktop as root; open the target with `O_NOFOLLOW` too.

**Same pattern elsewhere.** Other root programs that write fixed names in
`/tmp` or `system/cache/tmp` (grep `fopen(` with `B_SYSTEM_TEMP_DIRECTORY`).

---

## L2 — low — copies of the password are not wiped

**Where.**
- `distro/ui/PasswordControl.cpp:300-316`: revealing copies the text into a
  `BString`; `SetText("")` and the destructor free the text view's buffer
  without wiping (`BTextView` does not wipe).
- `R5Admin.cpp:296-305`: the flattened request is wiped in the client and in
  the server, but `write_port_etc()` copies it into a kernel port buffer,
  which is freed without wiping.
- The installer wipes its own message copies (`InstallWindow.cpp:1940`,
  `WorkerThread.cpp:224/646/1290`, `SudoServer.cpp:769-778`): good.

**Scenario.** A later memory disclosure (kernel heap or the installer's heap)
finds the new administrator's password. The installer restarts the machine
right after, so the window is short.

**Fix proposed.** Wipe in `BPasswordControl::SetText()` and the destructor
(and in the reveal copy); for ports, accept the limit and say so in
`docs/LIBR5.md`, or zero port message buffers in the kernel on free.

**Same pattern elsewhere.** Sign in, the administrator prompt and `sudo` use
the same control and the same port path.

---

## L3 — low — SystemCheck shifts by untrusted amounts

**Where.** `SystemCheck.cpp` `system_check_ntfs_journal()`:
`1U << (256 - sectorsByte)` for `sectorsByte` 0x81–0xE0 shifts by 32 or more,
and `1U << -recordByte` for `recordByte` ≤ −32 does too: undefined
behaviour in C++, decided by a byte on any disk the installer looks at. The
range checks after it then work on an unspecified value. The other bounds
in that parser (`apply_fixups()`, the attribute walk, the run list) are
checked correctly.

**Fix proposed.** Refuse exponents above 12 (4 KiB records) or 31 before
shifting, and use `memcpy` for the little-endian reads.

More generally: SystemCheck mounts every partition of every disk read-only to
look, so the kernel's NTFS, FAT, ext and BFS drivers parse whatever a plugged
in disk holds, as root, while the installer runs. A crafted stick is a
physical-access attack, so this stays low.

---

## L4 — low — boot entry details

**Where.** `distro/sudo/EfiBootEntry.cpp`.
- `order_bytes()` (line 498) ignores the result of `Append()`: with 2048
  entries in `BootOrder`, R5's entry plus the old 2048 exceed 4096 bytes and
  the last entry is silently dropped.
- `hard_drive_node()` (line 311) reads the primary GPT header and table
  without checking their CRCs, while the disk device manager may have used
  the backup GPT: the node can carry a signature of a different partition.
  `entriesBlock * blockSize` can overflow.
- The walk (line 600-607) reuses any `Boot####` whose device path equals
  R5's and rewrites its description and attributes: an entry another
  program made for the same fallback file is taken over.

**Fix proposed.** Fail when the order does not fit; check the header and
table CRCs (or ask the disk device manager for the partition's GUID); reuse
only an entry whose description is already "R5 Operating System".

---

## L5 — low — a login name may equal an existing group name

**Where.** `r5_admin_check_login_name()` (`R5Admin.cpp:1108`) reserves
`root sshd ftp nobody guest shared admin user`; `install_account_in()` checks
only `passwd` for a clash and renames the group named like the old login to
the new one (`SudoServer.cpp` group loop).

**Scenario.** Login `users`, `party` or `wheel` gives an account named like a
group; `wheel` is treated as an administrator group by
`ServerApp.cpp` (`{ "admin", "wheel" }`). Not an escalation by itself
(membership is what counts), but two groups with one name are possible after
the rename, and tools that look up by name pick one.

**Fix proposed.** Refuse a login that exists in `group`; add `wheel`, `users`,
`party` to the reserved list.

**Same pattern elsewhere.** Users & Accounts uses the same check.

---

## L6 — low — a failed account step leaves an administrator without a password

**Where.** `_InstallOnto()` (`WorkerThread.cpp:1667`): the copy (with the
image's `user` and an empty shadow hash, `r5_late_image:48-53`) comes before
the account step. If the account step fails, the stage error leaves the
copied volume.

**Scenario.** In partition mode the disk's EFI partition may already hold a
Haiku-family loader from an earlier installation; that loader boots the
first BFS volume on its disk, which can be this half-installed one. There,
`needs_first_password()` is true and whoever is at Sign in first chooses the
administrator's password.

**Fix proposed.** Copy the account files with the administrator locked
(`!` in shadow) and unlock only in the account step; or remove
`system/packages` (or write a "not finished" marker the loader honours) on any
error after the copy.

---

## L7 — low — root runs shell commands for the finish steps

**Where.** `WorkerThread.cpp:263-299`: `makebootable "<path>"`, `mkdir -p`,
`echo … >`, `rm -f` through `system()` as root, with `PATH` lookup.

**Scenario.** Today the path is the mount point of a volume the installer
named `R5`, so it cannot carry a quote. The pattern breaks as soon as a path
comes from elsewhere (an existing volume name in a later mode).

**Fix proposed.** `create_directory()`, `BFile`, `unlink()`, and `execv()` of
`makebootable` by absolute path.

---

## Info

**I1 — root programs read the live home.** The welcome screen, the
installer, its Deskbar pill and DriveSetup run as uid 0 before Sign in with
the environment of the user launch target, so their user settings and user
add-on folders are under `/boot/home`, which belongs to the live user after
the first Try R5 Sign in. On the medium that user is an administrator with an
empty password, so nothing is gained. It becomes an escalation wherever H1
applies to a real multi-user system, and the same question applies to every
root service that loads add-ons from `B_USER_*` folders (input_server, for
example). Not checked further.

**I2 — the `efi_vars` driver is a good model.** It checks `geteuid() == 0`
at open and again in every ioctl, accepts writes only to `Boot####`,
`BootOrder` and `BootNext` of the global GUID with the standard attributes,
refuses Secure Boot variables in the module, bounds sizes, copies user
buffers with `user_memcpy()` after `is_user_address_range()` over the whole
range, and the module serializes firmware calls with a mutex. No finding.

**I3 — `handle_install_account()` is well guarded.** Uid 0 only, target not
`/`, `/boot` or under it, a different `st_dev` than `/boot` checked on the
folder descriptor, `r5_admin_open_nofollow()` for the path, `O_NOFOLLOW` for
each file, write to a temporary name with `O_EXCL` and `renameat()`, shadow
`0600`, the password wiped from the request. No finding.

**I4 — the erase guard.** The worker refuses the device that holds `/boot`
and refuses every disk when it cannot tell (`_IsInstallationMedium()`), also
compares against the source partition's device, refuses read-only and file
devices, and re-reads the disk after unmounting. Partition IDs are never
reused, so the confirmed target in `_StartInstall()` cannot become another
disk; `ValidateCreateChild()` keeps free-space installs inside free space;
partition mode re-checks `install_partition_usable()` and the EFI
partition's other loaders before writing. Every existing partition asks
before it is erased. Erase mode itself does not look again for Windows or
BitLocker at the worker: by design, the alert named the disk.

**I5 — the EFI loader's fallback.** "The disk the loader came from first"
(`devices.cpp`, `r5_is_loader_disk()`) fixes the stick-before-disk order.
When the loader's own disk has no BFS volume the loader still boots the
first BFS volume in firmware order, which can be a plugged-in stick (Haiku
behaviour, physical access). The loader is not signed, so Secure Boot must
be off; there is no measured boot. Not a finding against this work.

**I6 — Windows checks.** BitLocker (`-FVE-FS-`), hibernation (`hiberfil.sys`
header), the NTFS journal state and LUKS, swap, ext and btrfs signatures are
read from the raw device or a read-only mount; the folder names on the EFI
partition decide "another system". The `hiberfil.sys` and
`Windows/System32` lookups follow whatever the mounted volume contains, but
only a yes/no comes back. No finding.

## Not checked (needs a run, hardware or firmware)

- C1 was found by reading; it needs the VirtualBox test described there.
- Whether the registrar refuses a second registration of a running service's
  signature (M2).
- The mode of `B_SYSTEM_TEMP_DIRECTORY` on the image (L1).
- Whether `sshd` (OpenSSH is in the image) is started on the medium and with
  which `PermitEmptyPasswords`; with H1 that decides whether the live `user`
  is reachable over the network.
- Real firmware behaviour of `BootOrder`/`BootNext` writes, flash wear, and
  vendor firmware that rewrites or drops entries; the hybrid-ISO refusal on
  real hardware.
- ntfsresize on Haiku devices (#5022); the read-only mounts of #5034 at run
  time.
- Kernel file-system drivers against crafted volumes (L3, second part).
- Nothing was built, booted or run for this audit.
