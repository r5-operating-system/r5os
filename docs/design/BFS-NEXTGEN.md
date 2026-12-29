<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright 2026 R5 Operating System Contributors -->

# BFS NeXTgen: a plan for R5's file system

Status: design only, no code. Working name "BFS NeXTgen" (owner, 14 Dec 2026).
Tracking issue: #5499.

BFS is the Be File System that R5 inherited from Haiku and BeOS. What makes it
special is that extended attributes, attribute indices and live queries are
part of the file system itself, and Tracker, Mail, People and many applications
are built on them. This document says what BFS is today, where it is weak, what
modern file systems offer, and how R5 can make BFS next-generation without
breaking the applications that rely on it.

## In short: where BFS is going

Written for readers who are not file-system developers (owner's request,
14 Dec 2026).

**The goal.** BFS gets faster and more reliable. What makes BFS special stays
as it is: extra data attached to a file (attributes) and searches that update
themselves (live queries). Programs notice nothing, except new options.

**Why not adopt ZFS or Btrfs?** Their licences do not fit R5. They are large
and use a lot of memory. And everything that makes BFS special would still have
to be built on top of them. So R5 improves its own BFS. The same BFS code also
runs in the boot loader, in the installer that runs from Windows and in BFS on
Windows, so those grow along with it.

**The way there, in four steps:**

1. **Phase 0: faster and safer, with nothing changed on the disk.**
   - Large folders open faster.
   - Deleting many files is faster and no longer stalls.
   - Searches start faster.
   - The SSD is kept in shape automatically (TRIM).
   - The disk check also looks at attributes and search indices.
   - Haiku can still read these disks as usual.
2. **Phase 1: the first real "NeXTgen".** Everything BFS keeps about files gets
   a checksum, so silent damage is noticed instead of quietly getting worse.
   Also:
   - After a crash, no half-deleted files are left behind.
   - A check in the background reports problems through Notifications.
   - Existing disks are converted automatically with an update, safely: a
     check comes first, and an interrupted conversion picks up where it
     stopped. USB sticks are not converted, and a line in Settings lets you
     keep the old format.
   - Haiku users can install R5's NeXTgen driver.
3. **Phase 2: large files and very many files.**
   - Small files take less space.
   - Large files are less fragmented.
   - Searching by name ignores upper and lower case ("how" also finds "How").
   - A partition can also be made smaller, which helps next to Windows.
4. **Phase 3: the modern extras.**
   - Snapshots: "put my system back to how it was this morning", taken
     automatically before every update.
   - Copying a large file is instant and takes no extra space.
   - Compression.
   - Checksums on the contents of files too, so a damaged photo is noticed.

**After that, each with its own design:** encryption of your own home folder,
unlocked when you sign in, and a disk-space limit per person.

Phase 0 comes first: it brings speed right away at little risk.

## 0. Owner's choices

Asked in the question dialog on 14 Dec 2026 (section 11). O1-O4 were asked
the same day, after section 3.1. Names and calls still go to the owner in an
inventory table before any code.

| # | Question | Choice |
|---|----------|--------|
| B1 | Route (A, B, C or D, section 8) | **D**: evolve BFS step by step; copy-on-write data later, inside the same BFS |
| B2 | Can Haiku still open an R5 disk once NeXTgen features are on | **"We make a Haiku driver for BFSng."** Haiku's own BFS driver refuses a NeXTgen volume (new `magic3`, section 7); R5 builds its NeXTgen add-on also as a driver that Haiku users can install. R5 does not send it to Haiku (AGENTS.md); it is offered from R5's own package repository and Releases. Section 7.1 |
| B3 | Existing disks: upgrade automatically or on request | **Automatically with an update.** With the safeguards in section 7.2, including the opt-out line in Settings and no automatic conversion of removable disks (both accepted by the owner) |
| B4 | What the first step contains | **Phase 0, then phase 1** (section 9) |
| O1 | Who tells the person about a scrub result (3.1) | **A small program in the person's session** (a launch_daemon job under `target desktop`) asks the BFS driver for the result and posts a `BNotification` |
| O2 | How applications make and list snapshots (3.1) | **A class in `BStorageKit`** (`BSnapshot`, with a roster shaped like `BVolumeRoster`: `GetNext()`, `InitCheck()`, `status_t`), built on an `r5_` C call |
| O3 | How compression is turned on for a folder (3.1) | **An attribute on the folder**; new files in it are compressed. Visible and settable in Tracker and with `addattr` |
| O4 | How the person sees the conversion at start (3.1) | **A progress bar on the boot screen** with a line that the disk is being updated |

## 1. Summary

- BFS today is a 64-bit journaled file system with block runs (a simple kind of
  extent), B+tree directories, attributes and indices. It has no checksums, no
  copy-on-write, no snapshots, no compression, no encryption, no sparse files,
  one small journal and one transaction at a time.
- Its weak points are mostly about **many files** (create, delete, list, query)
  and **robustness** (no way to notice silent damage; the check freezes the
  volume). Section 4 lists ten weak points with the source line that causes each
  and the fix.
- Adopting ZFS or Btrfs does not pay: licence (CDDL, GPL-2.0-only) against R5's
  MIT kernel code, the boot loader and the Windows-side BFS code, large size,
  and the attribute/index/query layer would still have to be written on top.
- **Route D (owner's choice).** Evolve BFS in place with feature flags (route A)
  for everything that fits the current layout, and add copy-on-write data in a
  later phase as new on-disk structures inside the same BFS code (the part of
  route B that is worth it). One code base, which the kernel, the boot loader,
  `bfs_shell`, R5 Setup for Windows and the parked `bfs_fuse` all share.
- **First useful step (phase 0)**, no format change, works on every existing
  disk: big-folder and mass-delete fixes, a larger journal on new volumes,
  automatic TRIM, a `checkfs` that also checks attributes and indices.
  **Phase 1** is the first NeXTgen format: checksums on all metadata, a
  checksummed journal, an orphan list and a background scrub.

## 2. What BFS is today

Sources: `haiku/src/add-ons/kernel/file_systems/bfs/` (Haiku's tree in this
repository) and R5's copies of seven of its files under
`distro/kernel/src/add-ons/kernel/file_systems/bfs/` (`BPlusTree.cpp`,
`Inode.cpp`, `Inode.h`, `Journal.cpp`, `Journal.h`, `Volume.cpp`,
`kernel_interface.cpp`). The R5 copies carry fixes from Haiku up to hrev60600,
air/OS and RenkuOS (damaged-disk checks, gap zeroing outside the journal, a
corrupt B+tree node size); none of them changes the on-disk format. Background
on the original design: Dominic Giampaolo, *Practical File System Design with
the Be File System* (Morgan Kaufmann, 1999); not re-read for this document.

### 2.1 On-disk layout

| Part | What it is | Where |
|------|-----------|-------|
| Superblock | 512 bytes at byte 512 of the volume: name, three magics, block size, block count, allocation groups, journal position, root directory, index directory, `flags` (only `CLEN`/`DIRT`), 8 reserved words | `bfs.h`, `disk_super_block` |
| Allocation groups | The volume is cut into groups of at most 65536 blocks (`ag_shift` 1..16); mkbfs aims for about 56 groups | `Volume.cpp`, `kDesiredAllocationGroups = 56` |
| Block bitmap | One bit per block, right after the superblock | `BlockAllocator.cpp` |
| Journal ("log") | One fixed area after the bitmap, 512, 2048 or 4096 blocks, chosen at format time | `Volume::CalculateLogSize()` |
| Block run | (group, start, length): up to 65535 contiguous blocks; BFS's form of an extent | `bfs.h`, `block_run`, `MAX_BLOCK_RUN_LENGTH` |
| Inode | Exactly one block (`inode_size == block_size` is checked at mount). Holds owner, mode, times, the data stream, and "small data": the name and small attributes packed into the rest of the block | `bfs.h`, `bfs_inode`, `small_data` |
| Data stream | 12 direct runs, one indirect run (a list of runs), one double-indirect area of fixed 4 KiB pieces | `bfs.h`, `data_stream`, `DOUBLE_INDIRECT_ARRAY_SIZE` |
| Directory | A B+tree of 1024-byte nodes, key = name, value = inode address | `BPlusTree.h`, `BPLUSTREE_NODE_SIZE` |
| Attributes | Small ones in the inode's small data; larger ones in an attribute directory (its own inode and B+tree) with one inode per attribute | `Attribute.cpp`, `Inode.cpp` |
| Indices | An index directory with one B+tree per indexed attribute; `name`, `size` and `last_modified` are created by default and updated by the file system itself | `Index.cpp` |
| Queries | Evaluated against an index B+tree, then filtered; live queries get updates when an index changes | `Query.cpp`, `Volume::UpdateLiveQueries()` |

### 2.2 Limits read from the code

| Limit | Value | Where |
|-------|-------|-------|
| Block size | 1, 2, 4 or 8 KiB. R5's installer uses 2 KiB, and 4 KiB on a disk with 4096-byte sectors | `Volume::Initialize()`; `r5_bfs_parameters()` |
| File name | 255 bytes | `INODE_FILE_NAME_LENGTH 256`, `BPLUSTREE_MAX_KEY_LENGTH 256` |
| Volume name | 31 bytes | `BFS_DISK_NAME_LENGTH 32` |
| Indexed value | first 255 bytes of an attribute | `MAX_INDEX_KEY_LENGTH 255` |
| Volume size | 2^31 groups of 2^16 blocks in the fields; not tested anywhere near that | `block_run` field widths |
| File size | Depends on fragmentation: an unfragmented file can be huge (runs of 65535 blocks); the double-indirect range uses fixed 4 KiB pieces and ends at 512 x 512 x 4 KiB = 1 GiB for 1-4 KiB blocks (8 GiB for 8 KiB blocks); past that, `EFBIG` | `Inode::_GrowStream()` area, `Utility.h` `get_double_indirect_sizes()` |
| Journal | 512 / 2048 / 4096 blocks (8 MiB with 2 KiB blocks on a disk over 1 GiB); the largest transaction is half the log | `CalculateLogSize()`, `Journal` constructor `fMaxTransactionSize` |
| Transactions | One journal, one running transaction for the whole volume, under one lock | `Journal::Lock()` |
| Timestamps | seconds in 48 bits, 16 bits of fraction | `INODE_TIME_SHIFT` |

### 2.3 What it does not have

- **No checksums.** The only `checksum()` in the add-on is a debug-tracing
  helper in `BlockAllocator.cpp`. Damage on the disk is only found when a
  structure no longer makes sense.
- **No copy-on-write, snapshots or clones.** Data is overwritten in place;
  only metadata goes through the journal.
- **No compression, encryption, deduplication, quotas or subvolumes.**
- **No sparse files.** A write past the end fills the gap with zeros (R5
  snippet in `Inode.cpp`).
- **No delayed allocation.** Blocks are chosen at write time (the original
  author's own `ToDo` list, 2008, "Future BFS").
- **Case-sensitive names only.**
- **TRIM only on request.** `B_TRIM_DEVICE` and the `fstrim` command exist;
  nothing in `distro/` runs it on a schedule (searched for `fstrim` and
  `B_TRIM_DEVICE`).
- **Check while mounted, but frozen.** `checkfs` goes the Haiku way:
  `BPartition::Repair()` calls the BFS disk system add-on
  (`BFSPartitionHandle::Repair()` in `haiku/src/add-ons/disk_systems/bfs`),
  which drives the check through the `BFS_IOCTL_START_CHECKING`,
  `BFS_IOCTL_CHECK_NEXT_NODE` and `BFS_IOCTL_STOP_CHECKING` calls of
  `bfs_control.h`. It runs on a mounted volume, but `CheckVisitor` holds the
  journal lock and the allocator lock for the whole run (`CheckVisitor.cpp`,
  lines 52-54), so nothing can be written until it ends. It has a bitmap pass
  and an index pass (`BFS_CHECK_PASS_BITMAP`, `BFS_CHECK_PASS_INDEX`); Haiku
  #15609 reports that it still misses attribute and index errors.
- **No resize in R5 itself.** `BFS_IOCTL_RESIZE` and `ResizeVisitor` exist, but
  the kernel's `bfs_resize()` hook is compiled out (`#if 0` in
  `kernel_interface.cpp`) and resizing is only offered in the `fs_shell`
  build (`B_DISK_SYSTEM_SUPPORTS_RESIZING_WHILE_MOUNTED` under `FS_SHELL`). So
  `bfs_shell` on Linux can grow a volume; DriveSetup in R5 cannot. A shrink
  path was not found.
  Since 26 Dec 2026 the kernel also refuses `BFS_IOCTL_RESIZE`. An inode that
  moves gets another number, because the number is its place on the disk. The
  VFS of `bfs_shell` can give a vnode another number
  (`fssh_change_vnode_id()`), the one of the kernel cannot. Turning the hook
  on needs that first, with the entry cache and the programs that remember a
  number (#6132).
- **Rename only while mounted.** `BVolume::SetName()` reaches
  `bfs_write_fs_stat()`, which writes the new name into the superblock. The
  disk system hook `set_content_name` is `NULL`, so DriveSetup cannot rename an
  unmounted BFS volume (Haiku #20390), although BFS reports
  `B_DISK_SYSTEM_SUPPORTS_CONTENT_NAME`.

### 2.4 Open problems in the tracker

From `tracker/haiku-open.csv` and GitHub issues on `r5-operating-system/r5os`
(state on 14 Dec 2026):

| Ticket | Problem | State |
|--------|---------|-------|
| Haiku #11399 (GitHub #1180) | Panic in `BPlusTree::Find()` | open |
| Haiku #19746 (GitHub #3664) | "inode at xx is already deleted" in the syslog | open |
| Haiku #19254 (GitHub #3450) | BFS does not use block-cache prefetching | open |
| Haiku #18781 (GitHub #3266) | EFI loader does not find a BFS boot volume on some hardware | open |
| Haiku #15179 (GitHub #1956) | Deadlock when unmounting a BFS image whose parent goes away | open |
| Haiku #20390 (GitHub #4000) | No way to rename a BFS volume without reformatting | open |
| Haiku #8884 (GitHub #818) | `recover` crashes | open |
| Haiku #15609 | `checkfs` does not find attribute and index errors | open (Haiku list) |
| Haiku #18650 | query takes long on the first search | open (Haiku list) |
| Haiku #1242 | writing small-data attributes at an offset ignores the offset | open (Haiku list) |
| Haiku #10765, #12676 | reports of text-file corruption | open (Haiku list), cause unknown |
| Haiku #15585 | I/O stalls for seconds, over 20 s reported, while creating or deleting many small files | open upstream ([ticket](https://dev.haiku-os.org/ticket/15585)) |
| GitHub #1719 (Haiku #14180), #2529 (Haiku #16830) | crash on a corrupt disk | closed, fixed in R5 |

### 2.5 R5 work that touches BFS

- **Boot loader.** `haiku/src/system/boot/loader/file_systems/bfs/` reads BFS
  (directories, files, links) to find the kernel and packages. Any change to
  how a file's blocks are found needs a matching loader change.
- **packagefs.** Packages are ordinary files on BFS; packagefs reads them
  through the VFS and has its own in-memory attribute indices. A new BFS
  feature is invisible to it unless the feature changes the VFS interface.
- **Installer and Recovery** (`docs/design/INSTALLER.md`, #5472). Formats BFS
  with 2 KiB blocks through `r5_initialize_partition()`.
- **R5 Setup for Windows** (`docs/design/WINDOWS-SETUP.md`, draft PR #5496).
  Writes BFS from Windows with Haiku's own BFS add-on compiled against
  `fs_shell`, the same way the build writes R5's images with `bfs_shell` on
  Linux, then runs `checkfs`.
- **BFS on Windows** (`bfs_fuse` against WinFsp, parked since 13 Nov 2026).
  Same add-on, same `fs_shell` back end.
- **bfs_big.** Haiku builds the same add-on a second time for big-endian BFS
  (old PowerPC BeOS disks).

Consequence for every option below: **one BFS add-on runs in five places**
(kernel, `bfs_shell` for the build, R5 Setup on Windows, `bfs_fuse`, and in
reduced form the boot loader). A plan that keeps one code base gets the
Windows tools for free; a plan that brings in a second file system has to port
that one five times.

## 3. What must stay

- Attributes as first-class data, of any type and size, readable with
  `fs_read_attr()`/`BNode::ReadAttr()`.
- Indices on any attribute, and queries (`BQuery`, `fs_open_query()`) with
  live updates.
- Node monitoring (`watch_node()`, `BNodeMonitor`), including attribute
  changes.
- MIME types in `BEOS:TYPE` and everything the registrar and Tracker build on
  them.
- The Storage Kit API and `libbe` ABI. Applications must not notice the change
  except through new, optional calls (for example "clone this file" or "this
  volume has snapshots"), shaped as in section 3.1.
- R5's account rules: another person's home stays closed, also through queries
  (R5 commit 9c41e24e65).

### 3.1 The Haiku/BeOS way: what each new piece uses

Added at the owner's request (14 Dec 2026), after a review of the first
version: every new piece is checked against what Haiku, BeOS and R5's own
libraries already have, before a name or a shape is chosen. Order of looking:
R5 libraries (`docs/LIBR5.md`), then Haiku's kits, add-ons and applications.
Where nothing fits, the row says so and the piece is an open point (O1-O4). The owner chose a direction for each on
14 Dec 2026 (section 0); names and calls still go to the owner in an
inventory table before any code (AGENTS.md, UI rule).

| Piece | What already exists (Haiku/BeOS or R5) | NeXTgen shape |
|-------|----------------------------------------|---------------|
| Attributes, indices, queries, live queries, node monitoring | `fs_attr.h`, `fs_index.h`, `fs_query.h`, `BNode`, `BQuery`, `watch_node()` | Unchanged. NeXTgen changes only what is on the disk below these calls |
| Turn NeXTgen on when formatting | BFS initialize parameters as driver-settings text (`noindex`, `block_size` in `bfs_disk_system.cpp`), DriveSetup's `InitializeParameterEditor` (`haiku/src/add-ons/disk_systems/bfs`), R5's `r5_initialize_partition()` | One more boolean, `nextgen`, and a check box in the existing editor |
| Convert an existing volume | `BPartition::SetContentParameters()` → disk system add-on → kernel hook `set_content_parameters`; DriveSetup's `ChangeParametersPanel` | Fill in the two hooks that are `NULL` in BFS today. The update service and DriveSetup both call `SetContentParameters()` |
| Check and repair | `checkfs` → `BPartition::Repair()` → `BFSPartitionHandle::Repair()` → `BFS_IOCTL_*CHECK*` (`bfs_control.h`) | Same path. `CheckVisitor` learns checksums, attributes and indices; the check stops holding the global locks |
| Background scrub, automatic TRIM | Kernel daemons (`register_kernel_daemon()`, `KernelExport.h`); `B_TRIM_DEVICE` and `BlockAllocator::Trim()`. launch_daemon only starts jobs on events, it has no timer | Both run inside the BFS driver as a low-priority kernel daemon, like other periodic kernel work. No new service, no new launch job |
| Tell the person about a scrub result | `BNotification` (user side only) | **O1.** A kernel driver cannot post a `BNotification`. Chosen (owner): a small program in the person's session, a launch_daemon job under `target desktop`, asks the driver for the result and posts the notification |
| Tell programs what a volume can do | `fs_info.flags` (`B_FS_HAS_ATTR`, `B_FS_HAS_QUERY`, ...) and `BVolume::KnowsAttr()`, `KnowsQuery()` | New bits in `fs_info.h` would change a header that `libbe` users share (AGENTS.md: no additions to `libbe`). So a quiet C call in `libr5storage`, `r5_volume_features()`, which asks the file system with an `ioctl`, in the style of `fs_stat_dev()` |
| Clone a file | Nothing in Haiku or BeOS; the file system interface (`fs_vnode_ops`) has no copy hook, and adding one changes the module interface of every file system | A BFS call in `bfs_control.h` next to the existing ones (`BFS_IOCTL_CLONE`), wrapped in `libr5storage` as a quiet C call `r5_clone_file()` on two open files. Tracker's `FSCopyFile()` and `cp` try it first and copy as today when it says `B_NOT_SUPPORTED` |
| Snapshots | Nothing in Haiku or BeOS. Nearest shape: a snapshot shown as a read-only volume, which `BVolume`, `BVolumeRoster` and Tracker already handle | **O2.** Creating, listing and removing snapshots is an object an application keeps, so a class in `BStorageKit` shaped like `BVolumeRoster`; chosen by the owner (14 Dec 2026); name and calls go to the owner in an inventory table first |
| Compression per file or folder | Nothing in Haiku (no `chattr`). BeOS habit: per-file settings as attributes | **O3.** Chosen (owner): an attribute on the folder that the file system reads; new files in that folder are compressed. Visible in Tracker, settable with `addattr` |
| Case-insensitive name search | `BQuery::PushString(value, true)`, used by Tracker's Find; it becomes a `[Hh][Oo][Ww]` pattern (`StringNode` in `QueryPredicate.cpp`) | No new call. The BFS query code recognises that pattern and uses the case-folded name index |
| Rename a volume | `BVolume::SetName()` (mounted, works); `BPartition::SetContentName()` → hook `set_content_name` (unmounted, `NULL` in BFS) | Fill in the hook (#20390) |
| Grow and shrink | `BPartition::Resize()` → hook `resize`; `ResizeVisitor` | Turn the compiled-out kernel hook back on; add shrink |
| The NeXTgen driver for Haiku | `file_system_module_info.identify_partition` and its priority | A second module from the same source (section 7.1) |
| Other systems on the disk before a conversion | `BStorageKit::BSystemCheck`, `r5_is_haiku_loader()` in `libr5storage` | Used as they are |
| Progress of a conversion at start | The boot screen (splash) | **O4.** Chosen (owner): a progress bar on the boot screen with a line that the disk is being updated. How the driver hands its progress to the boot screen is not designed |
| The opt-out line in Settings | Settings page rules (AGENTS.md "Settings window") | An inventory table to the owner before code |
| Encryption of a person's home (phase 4) | `BKeyStore` (Haiku's key store, R5's copy in `distro/keystore`), Sign in | Own design later; keys through `BKeyStore` |
| BFS on Windows | `fs_shell` and `bfs_shell` (`haiku/src/tools`) | The Windows back end of `docs/design/WINDOWS-SETUP.md`; NeXTgen comes with the shared add-on |

Names in earlier versions of this document that did not follow this table
(a `checkfs --upgrade` option, a parameter `nextgen 1`) are replaced above.

## 4. Where BFS is weak today

Requested by the owner through the lead (14 Dec 2026): "very many files in one
folder, or on one volume, is slow in BFS". Nothing here was measured for this
document; the causes below are read from the source, and the symptoms come from
the tickets and forum threads cited. Each weak point has a fix in the roadmap
(section 9); "W" numbers are used there.

### W1. Many files in one folder: listing and opening

**Symptom.** Folders with tens of thousands of entries are slow to show and
slow to empty. A Haiku forum thread asks at what size a BFS directory becomes a
problem ([discuss.haiku-os.org](https://discuss.haiku-os.org/t/bfs-directory-size-limits/15081));
another reports slow deletion from about 40,000 files, depending on the file
count, not the size
([discuss.haiku-os.org](https://discuss.haiku-os.org/t/why-is-networking-and-deleting-trash-sooooooo-slooooooow/9327)).
No published Haiku benchmark with numbers was found.

**Why.** Finding one name is fast: a directory is a B+tree, so lookup is
logarithmic. The cost is everything around it:

- A directory entry holds only name and inode address. To show a folder,
  Tracker needs type, size, date and icon, so every entry means reading its
  inode, and **each inode is a whole block of its own** (`inode_size ==
  block_size`), scattered over the disk. 40,000 files = 40,000 random block
  reads before attributes.
- Attributes that do not fit in the inode's small data live in an attribute
  directory: one more inode and one more B+tree per file.
- BFS does not prefetch (Haiku #19254).
- B+tree nodes are 1024 bytes regardless of block size, so a big directory is
  a deep tree of small nodes.

**How others do it.** ext4 and XFS keep the file type in the directory entry
so a listing can skip the inode for many uses (ext4 `filetype` feature; XFS
`ftype`). ext4 and Btrfs store small file data and attributes inline in the
inode or tree leaf. Several file systems pack many inodes in one block (ext4's
inode tables, XFS's inode chunks of 64). (General knowledge of these formats;
the exact feature pages were not fetched for this document.)

**Fix in NeXTgen.** Phase 0: read ahead the inodes of a directory in tree order
when it is listed, and use block-cache prefetch (#19254). Phase 2: a type and
size hint in the directory entry, several inodes per block ("put more than
just an inode into a block" is already on the original author's `ToDo`), and
directory B+tree nodes of a full block.

### W2. Many files on one volume: create and delete

**Symptom.** Unpacking or deleting a source tree stalls all I/O for seconds,
"over 20 seconds", even on other disks (Haiku #15585, open upstream,
[ticket](https://dev.haiku-os.org/ticket/15585)). Emptying the Trash with many
files is slow (forum thread above).

**Why.** Every create or delete changes, in one transaction: the directory
B+tree, the volume-wide `name` index B+tree (all names of all files on the
volume in one tree), the `size` and `last_modified` index trees, the inode, and
the block bitmap. All transactions go through **one journal with one lock**
(`Journal::Lock()`), and the journal is small (8 MiB with 2 KiB blocks). When
it fills, everything waits until the log is written back (`Journal.cpp`,
`_TransactionSize() > fLogSize`). A delete of a file still in use leaves the
inode allocated until the last close; a crash in between leaks it, which is
why `checkfs` exists ([Axel Dörfler, "Why BFS needs chkbfs",
2007](https://www.haiku-os.org/blog/axeld/2007-10-05_why_bfs_needs_chkbfs/)).

**How others do it.** ext4 (jbd2) and XFS batch many operations into one
journal commit ("group commit") and size the journal to the volume; XFS uses
allocation groups so allocation can run in parallel and keeps an unlinked-inode
list so a crash does not leak inodes (XFS online fsck design,
[kernel.org](https://docs.kernel.org/6.18/filesystems/xfs/xfs-online-fsck-design.html)).

**Fix in NeXTgen.** Phase 0: new volumes get a journal sized to the volume
(the size is read from the superblock, so old drivers understand it), and
transactions that only touch the same directory are joined. Phase 1: an orphan
list in the superblock area (files deleted while open) so a crash no longer
leaks inodes. Phase 2: per-group allocator locks and a journal that commits
asynchronously while the next transaction fills.

### W3. Index updates on every change

**Why.** Each create, rename, delete, resize and modification time change
updates the `name`, `size` or `last_modified` index: a remove and an insert in
a B+tree, inside the journal, plus a check of every live query
(`Index::Update()`, `Volume::UpdateLiveQueries()`). Many files with the **same
value** (size 0, the same second) become "duplicates": arrays of at most 125
values, or fragments of 7, chained together (`NUM_DUPLICATE_VALUES`,
`NUM_FRAGMENT_VALUES`). Haiku already scrambles the low bits of timestamps to
spread identical times, because identical timestamps made queries slow
(`unique_from_nsec()` comment in `bfs.h`). The original `ToDo` lists "delayed
index updating" as future work.

**How others do it.** No mainstream file system has BFS-style indices; this is
BFS's own feature. The usual database answer is a composite key (value, then
object id), so equal values are just neighbouring keys and no duplicate chains
exist.

**Fix in NeXTgen.** Phase 0: during one transaction, update `size` and
`last_modified` once per file at the end, not on each write. Phase 1: index
trees with composite keys (value + inode number) for new indices and new
volumes; duplicate chains go away.

### W4. Small files take a whole block

**Why.** An inode is a full block (2 KiB on R5's installs) even for a 10-byte
file, and its data needs another block. The name and small attributes share
the inode's small data; larger attributes need their own inode.

**How others do it.** ext4 `inline_data`, Btrfs inline extents and XFS local
format directories keep tiny data inside the inode or the tree leaf. (General
knowledge; not fetched.)

**Fix in NeXTgen.** Phase 2: inline data for small files (data in the
inode's small-data area when it fits) and several inodes per block.

### W5. Allocation and fragmentation

**Why.** Blocks are chosen when written, with no delayed allocation. One lock
covers the allocator for the whole volume (`BlockAllocator::fLock`; the
original `ToDo` notes it as a "global lock"). Free space is found by scanning
the bitmap. A run is at most 65535 blocks; a file past its indirect range
continues in fixed 4 KiB pieces with a 1 GiB ceiling for that range (2.2).

**How others do it.** ext4, XFS and Btrfs use extent trees and delayed
allocation; XFS keeps free space in B+trees per allocation group rather than a
bitmap (general knowledge of these formats).

**Fix in NeXTgen.** Phase 2: an extent tree for large files (new inode flag),
delayed allocation, per-group free-space summaries.

### W6. No way to notice silent damage

**Why.** No checksums (2.3). A bit flip in a B+tree node is found only if the
node no longer parses; a bit flip in data is never found. `checkfs` misses
attribute and index errors (#15609). Crashes on corrupt disks were fixed one by
one (#14180, #16830).

**How others do it.** ext4 has `metadata_csum` (crc32c on all metadata and the
jbd2 journal; [kernel.org](https://docs.kernel.org/filesystems/ext4/checksums.html)).
XFS v5 checksums metadata. Btrfs, ZFS and bcachefs checksum data too
([Btrfs, kernel.org](https://docs.kernel.org/filesystems/btrfs.html)). ReFS
always checksums metadata and data only when "integrity streams" are on
([Microsoft Learn](https://learn.microsoft.com/windows-server/storage/refs/integrity-streams)).
APFS checksums metadata, not user data (secondary source:
[Wikipedia](https://en.wikipedia.org/wiki/Apple_File_System); Apple's reference
not checked).

**Fix in NeXTgen.** Phase 1: checksums on all metadata and the journal.
Phase 3: data checksums, which need copy-on-write data (section 6).

### W7. The check freezes the volume

**Why.** `checkfs` holds the journal and allocator locks for the whole run
(2.3).

**How others do it.** XFS has online scrub and repair that check one part
while the rest keeps working
([kernel.org](https://docs.kernel.org/6.18/filesystems/xfs/xfs-online-fsck-design.html));
Btrfs and ZFS scrub in the background.

**Fix in NeXTgen.** Phase 0: `checkfs` checks attributes and indices.
Phase 1: a background scrub that checks one allocation group at a time with
the checksums, without the global locks, and reports to Notifications.

### W8. Cache and read-ahead

**Why.** BFS reads metadata block by block through the block cache and does not
use its prefetch (#19254). The first query after start reads whole index trees
from disk (#18650).

**Fix in NeXTgen.** Phase 0: prefetch for B+tree walks and directory listings;
read the `name` index tree ahead when a query starts.

### W9. No sparse files

**Why.** A write past the end fills the gap with real zeros, which costs time
and space (virtual-machine disks, databases, downloads that write out of
order).

**Fix in NeXTgen.** Phase 2: holes in the extent tree.

### W10. Name queries are case-sensitive

**Why.** The `name` index compares bytes; a query for `*[Hh][Oo][Ww]*` cannot
use it (original `ToDo`). Users expect "how" to find "How".

**How others do it.** ext4 and F2FS have an optional case-folding
(`casefold`) feature per directory (general knowledge; not fetched).

**Fix in NeXTgen.** Phase 2: a second, case-folded name index used by queries;
file names themselves stay case-sensitive.

## 5. What modern file systems offer

What each feature gives the user, and what it costs. Sources are given per
row; "general knowledge" means not checked against a primary source for this
document.

| Feature | Gives the user | Costs | Who has it |
|---------|---------------|-------|-----------|
| Metadata checksums | Damage is found instead of spreading; better repair | Little CPU (crc32c is hardware-assisted on x86-64 and ARMv8); a few bytes per structure | ext4 `metadata_csum` ([kernel.org](https://docs.kernel.org/filesystems/ext4/checksums.html)), XFS v5, Btrfs, ZFS, ReFS, APFS |
| Data checksums | Silent corruption of photos and documents is found; with two copies, repaired | Needs copy-on-write or data journaling, otherwise a crash leaves data and checksum out of step; ReFS says integrity streams turn every write into allocate-on-write and advises them off on performance-sensitive systems ([Microsoft Learn](https://learn.microsoft.com/windows-server/storage/refs/integrity-streams)) | Btrfs, ZFS, bcachefs, ReFS (optional) |
| Copy-on-write | Never half-old, half-new data after a crash; base for snapshots and clones | Fragmentation of files rewritten in place; more writes; complex free-space handling | Btrfs, ZFS, bcachefs, APFS, HAMMER2 |
| Snapshots | "Go back to this morning", safe updates (snapshot before an update) | Space held by old data; harder free-space accounting | Btrfs, ZFS, APFS, HAMMER2 ([DESIGN](https://gitweb.dragonflybsd.org/dragonfly.git/blob/2910a90c0cbd5e37a2c401f5ca63d4f6944351f1:/sys/vfs/hammer2/DESIGN)) |
| Clones / reflinks | Copying a large file is instant and takes no space | Needs reference counts on extents | Btrfs ([kernel.org](https://docs.kernel.org/filesystems/btrfs.html)), XFS, APFS, ReFS block cloning ([Microsoft Learn](https://learn.microsoft.com/windows-server/storage/refs/block-cloning)) |
| Compression | More space, often faster on slow disks | CPU; random writes into a compressed file are harder | Btrfs zlib/lzo/zstd (man page, [Arch](https://man.archlinux.org/man/btrfs.5.en)), ZFS, F2FS, HAMMER2 LZ4/zlib |
| Encryption per volume | A stolen disk is unreadable | Key at boot; R5 already plans BitLocker-style questions for the installer | dm-crypt, BitLocker, APFS, ZFS native |
| Encryption per folder/file | Each person's home has its own key, unlocked at Sign in | Metadata other than names stays readable ([fscrypt, kernel.org](https://docs.kernel.org/filesystems/fscrypt.html)) | ext4/F2FS/UBIFS fscrypt, APFS |
| Deduplication | Equal blocks stored once | Online dedup needs a table in RAM; FreeBSD's handbook advised about 5 GB RAM per TB deduplicated ([FreeBSD 11.4 handbook](https://docs-archive.freebsd.org/doc/11.4-RELEASE/usr/local/share/doc/freebsd/handbook/zfs-advanced.html)); ~320 bytes per entry ([Oracle](https://www.oracle.com/technical-resources/articles/it-infrastructure/admin-o11-113-size-zfs-dedup.html)) | ZFS, Btrfs (offline, via reflink), HAMMER2 |
| Extents + delayed allocation | Less fragmentation, faster large files | More complex allocator; data waits longer in RAM | ext4, XFS, Btrfs |
| Online grow/shrink | Resize without reformatting (needed for dual boot next to Windows) | Shrink must move data | ext4 (grow online), XFS (grow only), Btrfs (both) — general knowledge |
| Online check and repair | No downtime to check | Large design; XFS's took years ([kernel.org](https://docs.kernel.org/6.18/filesystems/xfs/xfs-online-fsck-design.html)) | XFS, Btrfs scrub, ZFS scrub |
| TRIM | SSD stays fast; less wear | Little; done in batches it costs nothing noticeable | all; BFS has it on request only |
| Case-insensitive option | "how" finds "How"; Windows-like behaviour | Unicode folding tables; two names may collide | ext4/F2FS casefold, APFS, NTFS, ReFS |
| Quotas | Limit per person | Accounting on every allocation | ext4, XFS, Btrfs qgroups, ZFS |
| Subvolumes | Separate snapshot and quota units in one volume | Complexity in the VFS (many roots) | Btrfs, ZFS datasets, APFS volumes |
| Multi-device / RAID | Two disks as one, self-healing | Large; Btrfs RAID5/6 still has the write hole per its own developer docs ([btrfs-progs design doc](https://sources.debian.org/data/main/b/btrfs-progs/6.17.1-1/Documentation/dev/design-raid-stripe-tree.txt)) | ZFS, Btrfs, bcachefs |

### 5.1 The candidates

| File system | Licence | Notes for R5 |
|-------------|---------|-------------|
| OpenZFS | CDDL-1.0 | Most complete (checksums, CoW, snapshots, compression, encryption, RAID). Large and RAM-hungry. CDDL is file-level copyleft; mixing with GPL is disputed ([SFC](https://sfconservancy.org/blog/2016/feb/25/zfs-and-linux/), [Canonical](https://canonical.com/blog/zfs-licensing-and-linux)). FreeBSD ships it with a BSD kernel. |
| Btrfs | GPL-2.0-only | Checksums, CoW, snapshots, reflinks, compression, scrub ([kernel.org](https://docs.kernel.org/filesystems/btrfs.html)). Haiku has its own MIT Btrfs add-on (`haiku/src/add-ons/kernel/file_systems/btrfs`), written from scratch, partly writable; not a port of the Linux code. |
| bcachefs | GPL-2.0-only | Modern design, but removed from Linux mainline in 6.18 and now an external DKMS module ([LWN](https://lwn.net/Articles/1040120), [The Register](https://www.theregister.com/2025/09/25/bcachefs_dkms_modules/)). Too unsettled to adopt. |
| APFS | proprietary | Reference for ideas (clones, snapshots, encryption), not for code. |
| ReFS | proprietary | Same; also a reference for "data checksums optional per file". |
| XFS | GPL-2.0 (Linux) | Haiku has an MIT read-only XFS add-on. Its online fsck and allocation groups are good models for BFS. |
| ext4 | GPL-2.0 (Linux) | Haiku has an MIT ext2/3/4 add-on. `metadata_csum`, inline data and casefold are good models for feature flags on an old format. |
| F2FS | GPL-2.0 (Linux) | Flash-oriented log-structured design ([kernel.org](https://docs.kernel.org/7.0/filesystems/f2fs.html)); idea source for SSD-friendly allocation. |
| HAMMER2 | DragonFly BSD; licence of the HAMMER2 sources not checked | Copy-on-write, writable snapshots, LZ4/zlib compression, dedup ([DESIGN](https://gitweb.dragonflybsd.org/dragonfly.git/blob/2910a90c0cbd5e37a2c401f5ca63d4f6944351f1:/sys/vfs/hammer2/DESIGN), [Wikipedia](https://en.wikipedia.org/wiki/HAMMER2)). Closest in spirit (one developer's clean design), but tied to DragonFly's kernel. |

The Haiku project itself said in 2007 that some BFS problems can only be fixed
by breaking compatibility and that it planned a successor for after R1
([Haiku blog](https://www.haiku-os.org/blog/axeld/2007-10-05_why_bfs_needs_chkbfs/)).
No such successor exists in the Haiku tree.

## 6. Two design facts that shape the options

1. **Data checksums need copy-on-write data.** If data is overwritten in place,
   a crash can leave new data with an old checksum (or the reverse), and the
   file system would then call good data damaged. That is why ext4 checksums
   only metadata (which goes through the journal), and why ReFS turns integrity
   streams into allocate-on-write. Metadata checksums fit BFS as it is; data
   checksums, snapshots and clones all need one new thing: data blocks that
   are written to a new place and shared by reference count.
2. **Old BFS drivers do not know feature flags.** Haiku's and BeOS's BFS check
   magics, byte order and sizes (`disk_super_block::IsValid()`), and copy the
   8 reserved words back unchanged. So a flag there is ignored by an old
   driver: it would mount the volume read-write and leave checksums stale. To
   keep a NeXTgen volume safe, an incompatible feature must change something
   an old driver checks (in practice the third magic), which makes Haiku and
   BeOS refuse the volume entirely. There is no "read-only for old drivers"
   middle way without changing those drivers (question B2).

## 7. The feature-flag scheme (used by routes A and D)

- Three words from `_reserved[8]`: `compat`, `ro_compat`, `incompat`, like
  ext4. A fourth holds the checksum type (crc32c), a fifth a volume UUID
  (needed in checksums so a block from another volume or an old copy is
  caught).
- Any volume with an `incompat` or `ro_compat` bit gets `magic3` =
  `BFS_NEXTGEN_MAGIC3`. R5's driver accepts both values; Haiku and BeOS see a
  bad superblock and do not mount it.
- Features without an on-disk change (phase 0) set no bits and keep the old
  magic, so such volumes stay fully Haiku-compatible.
- `mkbfs`, `DriveSetup`, `r5_initialize_partition()` and R5 Setup for Windows
  get the features through the BFS initialize parameters that already exist.
  They are driver-settings text read with `get_driver_boolean_parameter()` in
  `bfs_disk_system.cpp`, today `noindex`, `verbose` and `block_size`. A new
  boolean `nextgen` follows the same form (`block_size 2048 nextgen true`), and
  DriveSetup's existing `InitializeParameterEditor` gets a check box for it.
- An existing volume is converted through Haiku's own "change parameters"
  path: `BPartition::SetContentParameters("nextgen true")`, which reaches the
  disk system add-on and the kernel hook `set_content_parameters`. Both are
  `NULL` in BFS today and are filled in for this. DriveSetup's
  `ChangeParametersPanel` shows it by hand; the update service calls the same
  function (section 7.2). No new command-line tool and no new `checkfs`
  option.

### 7.1 A NeXTgen driver for Haiku (owner's choice B2)

- The same add-on source is built a second time against Haiku's headers as a
  separate file system module (working name `bfs_nextgen`) whose
  `identify_partition` hook accepts only volumes with the NeXTgen `magic3`.
  Haiku's disk device manager asks every file system module and takes the
  highest answer; Haiku's own `bfs_identify_partition()` answers `0.85` for a
  classic volume and `-1` for a superblock it does not accept, so the two
  modules never claim the same volume. Shipped as a package it installs in
  the system's add-on folder. Whether Haiku also loads it from
  `non-packaged` was not checked.
- It is offered as a Haiku package from R5's own package repository and as a
  file on R5's GitHub Releases. Nothing goes to Haiku's repositories or
  review (AGENTS.md).
- Licence: MIT, like the BFS code it is built from.
- It is the add-on built for Haiku; the Haiku boot loader is not changed, so
  Haiku cannot boot from a NeXTgen volume, only open it.
- The same build check runs for it in every phase, so it never lags behind the
  format: a phase is done when R5, `bfs_shell`, R5 Setup for Windows and the
  Haiku driver all mount its volumes.

### 7.2 Automatic upgrade with an update (owner's choice B3)

An automatic format change on every R5 disk is the riskiest step in this plan.
Points 1-5 are what makes the choice safe and come with it. Points 6 and 7 were proposed by this document and accepted by the owner on 14 Dec 2026:

1. **Readers first.** The update that brings phase 1 brings the new driver,
   the new boot loader and a NeXTgen-capable Recovery, but does not convert
   anything. The conversion happens at the earliest one update later, after
   the new boot loader has started R5 successfully, so a machine that cannot
   start with the new loader never has a converted disk.
2. **Check first.** A full `checkfs` must pass before the conversion starts.
   If it finds damage, the conversion is skipped and the person is told,
   with a link to repair.
3. **At start, before the volume is used.** The update service only asks for
   the conversion: it calls `BPartition::SetContentParameters("nextgen
   true")`, which on a mounted volume records "convert at next mount" in the
   superblock. The BFS driver itself converts during the next mount, before
   anything else writes to the volume. How its progress reaches the boot
   screen as a progress bar was chosen by the owner (O4); how the driver hands
   its progress over is not designed yet.
4. **Resumable.** The conversion records how far it got in the superblock
   area; after a crash or power loss it continues, and the old magic stays
   until the last block is done, so a half-converted volume is still a
   valid classic BFS volume.
5. **Other systems on the disk.** Before converting, R5 looks for other
   systems that may mount the volume with the calls it already has in
   `libr5storage`: `BStorageKit::BSystemCheck` (other operating systems on a
   disk) and `r5_is_haiku_loader()` (a Haiku loader on an EFI partition). It then says that Haiku needs the
   NeXTgen driver (7.1). R5 Setup for Windows and `bfs_fuse` get NeXTgen in the
   same release.
6. **Opt-out.** A line in Settings, Information ("Keep the classic BFS
   format"), for people who boot the same disk in Haiku without the driver.
   This is a safety valve, not a second default.
7. **Removable disks** (USB sticks with BFS) are not converted automatically;
   only the volumes R5 starts from and its other internal BFS volumes.

## 8. Options

| | A. Evolve BFS in place | B. New format "BFS2" | C. Adopt ZFS or Btrfs, add BFS features on top | D. Mix: A now, CoW data later inside BFS |
|---|---|---|---|---|
| What | Feature flags; checksums, bigger journal, orphan list, extent tree, inline data, case-folded index | A new on-disk format designed from scratch with CoW, keeping BFS's attributes, indices and queries | Port OpenZFS (CDDL) or write on Btrfs/bcachefs (GPL); store attributes as xattrs; build indices and queries as a separate layer | Route A for phases 0-2; in phase 3 add CoW data extents with reference counts, data checksums, snapshots, clones and compression as new structures in the same BFS |
| User gets | Robustness and speed soon; existing disks keep working | Everything, but late | Mature checksums, snapshots, compression | Robustness and speed soon; snapshots, clones and compression later, on the same disks |
| Effort (AI sessions, testing is the bottleneck) | Phases 0-2: about 10-15 sessions plus test rounds | 40+ sessions before anything ships; second code base for loader, `bfs_shell`, Windows | Port: 30+ sessions; index/query layer: 15+; boot loader and Windows tools: again | Phases 0-2 as A; phase 3: about 15-20 sessions |
| Risk | Low per step; each step is small and testable | High: a new file system takes years to trust | High: licence, size, RAM, attribute performance (ZFS xattrs are not BFS small data), two code bases | Low early, medium in phase 3 |
| Licence | All MIT (Haiku's BFS is MIT) | MIT | CDDL-1.0 files stay CDDL (allowed next to MIT, as in FreeBSD; may never be combined with R5's GPL-2.0-only modules in one binary); Btrfs/bcachefs code makes the add-on GPL-2.0-only, and the boot loader and R5 Setup for Windows would then contain GPL code too | MIT |
| Boot loader | Reads checksummed blocks unchanged (checksum is ignored); needs code for extent trees and inline data (phase 2) | New reader | New reader (GPL/CDDL in the loader) | As A; phase 3 needs CoW extent reading |
| packagefs | Unchanged | Unchanged | Unchanged | Unchanged |
| Windows side (`bfs_shell`, R5 Setup, `bfs_fuse`) | Same add-on; gets every feature with the rebuild | Second add-on to port | Port ZFS/Btrfs to Windows too, or keep BFS there and lose the point | Same add-on |
| Haiku can read the disk | Phase 0 yes; NeXTgen volumes with R5's Haiku driver (7.1) | Only with a new driver | Only with a ZFS/Btrfs driver | As A |
| Recommendation | Good, but stops short of snapshots | No | No | **Yes** |

## 9. Roadmap (route D)

Every phase: `checkfs` and the boot loader learn the new structures in the
same change; `bfs_shell`, R5 Setup for Windows and `bfs_fuse` get them by
rebuilding the shared add-on.

### Phase 0: faster and safer BFS, no format change

Works on every existing disk; Haiku can still read them.

| Fix | Weak point |
|-----|-----------|
| Read ahead the inodes of a directory in tree order when listing; use block-cache prefetch | W1, W8 |
| Read the index tree ahead when a query starts | W8 |
| New volumes get a journal sized to the volume (exact size after measuring; the field is the 16-bit run length, so at most 65535 blocks) | W2 |
| `size` and `last_modified` index updated once per file per transaction | W3 |
| Join transactions that only touch the same directory | W2 |
| Merge and free nearly-empty B+tree nodes after deletes (on the original `ToDo`) | W1, W2 |
| `checkfs` checks attributes and indices (#15609) | W6 |
| Automatic TRIM once a week and after deleting a lot, through the existing `B_TRIM_DEVICE` | — |
| Rename an unmounted volume in DriveSetup: fill in the `set_content_name` hook (#20390); renaming a mounted one already works through `BVolume::SetName()` | — |
| Fix the open crash tickets (#11399, #19746) | W6 |

### Phase 1: NeXTgen 1, robust metadata

First format change (`incompat` bit, new `magic3`).

| Fix | Weak point |
|-----|-----------|
| crc32c with the volume UUID on the superblock, bitmap blocks, inodes, B+tree nodes, attribute and index trees | W6 |
| Checksummed journal records; replay stops at the first bad record | W6, W2 |
| Orphan list: files deleted while open are freed after a crash | W2 |
| Index trees with composite keys (value + inode) for new indices | W3 |
| Background scrub, one allocation group at a time, results in Notifications | W7 |
| Automatic conversion of existing volumes, one update after the readers, through `BPartition::SetContentParameters()` (7.2); by hand in DriveSetup | — |
| The NeXTgen driver for Haiku, from R5's package repository (7.1) | — |

### Phase 2: NeXTgen 2, big and many files

| Fix | Weak point |
|-----|-----------|
| Extent tree for large files; holes (sparse files) | W5, W9 |
| Delayed allocation; per-group allocator locks and free-space summaries | W5, W2 |
| Inline data for small files; several inodes per block | W4, W1 |
| Type and size hint in directory entries; full-block directory nodes | W1 |
| Case-folded name index for queries | W10 |
| Asynchronous journal commit | W2 |
| Online shrink (needed for dual boot) | — |

### Phase 3: NeXTgen 3, copy-on-write data

| Fix | Gives |
|-----|-------|
| Data extents written to a new place, reference-counted | base for the rest |
| Data checksums, verified on read and by the scrub | W6 for data |
| Clones through a BFS call and an `r5_` function (section 3.1), used by Tracker's copy (`FSCopyFile()` in `FSUtils.cpp`) and `cp` | instant copies |
| Snapshots per volume, mountable read-only; one before every system update | "go back" |
| Compression per file or folder (zstd, LZ4) | space |

### Phase 4: later, each its own design

Encryption of a person's home with a key unlocked at Sign in (fscrypt-style),
quotas per person, offline deduplication through clones. Online deduplication
and multi-disk RAID are not planned.

### Third-party code the roadmap would use

| Piece | Licence | Use |
|-------|---------|-----|
| zstd | BSD-3-Clause or GPL-2.0 (dual); BSD used | phase 3 compression |
| LZ4 | BSD-2-Clause | phase 3 compression |
| crc32c | R5's own, or an existing MIT/BSD table implementation; to be chosen in phase 1 | phase 1 |

Each goes through the licence report of `docs/LICENSING.md` before it is added.

## 10. Testing

- **Unit and image tests on Linux:** `bfs_shell` already runs the real add-on
  on a host. Every phase adds scripted tests there: create, fill, crash
  (stop the shell mid-transaction), replay, `checkfs`.
- **Crash consistency:** a write-log device in `fs_shell` that records every
  block write, then replays each prefix and runs `checkfs` on it (the
  approach of Linux's dm-log-writes). No such tool exists in R5 yet.
- **Fuzzing:** a fuzz target that mounts a damaged image in `bfs_shell`
  (60 seconds per target, R5 rule).
- **Compatibility:** phase-0 volumes mounted in an unmodified Haiku; phase-1
  volumes refused by it.
- **QEMU:** boot from a NeXTgen volume, packagefs, queries, Tracker.
- **Hardware:** install on a test machine next to Windows, boot, update.
- **Windows:** R5 Setup's test (initialize, copy, `checkfs`) with NeXTgen on.
- **Performance:** a fixed benchmark before phase 0 and after each phase:
  create, list and delete 100,000 files in one folder; unpack a source tree;
  first query after boot. Nothing in this document was measured.

## 11. Questions to the owner

Asked in the question dialog on 14 Dec 2026; answers in section 0.

1. **B1 Route.** Recommended: D. Owner: D.
2. **B2 Haiku compatibility.** Recommended: R5's own disks may use NeXTgen;
   Haiku then no longer opens them. Owner: "We make a Haiku driver for
   BFSng" (7.1).
3. **B3 Existing disks.** Recommended: upgrade only on request. Owner:
   automatically with an update (7.2).
4. **B4 First step.** Recommended: phase 0 first, then phase 1. Owner: the
   same.
5. **O1 Scrub notification.** Recommended: a small program in the person's
   session. Owner: the same.
6. **O2 Snapshots.** Recommended: a class in `BStorageKit` shaped like
   `BVolumeRoster`. Owner: the same.
7. **O3 Compression.** Recommended: an attribute on the folder. Owner: the
   same.
8. **O4 Conversion at start.** Recommended: a progress bar on the boot screen.
   Owner: the same.

## 12. Not verified

- No benchmark was run. All speed claims are from the source and from the
  cited tickets and forum threads.
- Facts marked "general knowledge" about ext4, XFS, Btrfs and F2FS were not
  checked against a primary source for this document.
- APFS not checksumming user data comes from Wikipedia, not Apple's reference.
- HAMMER2's licence was not checked.
- The effort estimates are rough and assume the R5 way of working (AI
  sessions; testing is the bottleneck).
- Whether R5's EFI loader problem (#18781) is BFS-related was not looked at.
- Whether Haiku loads a file system module from `non-packaged` (7.1).
- O1-O4 of section 3.1 are chosen in principle; their names and calls are not
  designed, and the hand-over of conversion progress to the boot screen is open.
