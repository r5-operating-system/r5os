# R5OS changelog (lokaal)

<!-- changelog-archive: begin -->
Older entries are in `docs/changelog/`, one file per ISO week (Monday to Sunday), moved word for word by `scripts/changelog-archive.py`. Search there too (`grep -r <term> CHANGELOG.md docs/changelog/`).

- [2026-W49](docs/changelog/2026-W49.md): 2026-11-30 to 2026-12-06, 93 entries
- [2026-W48](docs/changelog/2026-W48.md): 2026-11-23 to 2026-11-29, 105 entries
- [2026-W47](docs/changelog/2026-W47.md): 2026-11-16 to 2026-11-22, 239 entries
- [2026-W46](docs/changelog/2026-W46.md): 2026-11-09 to 2026-11-15, 183 entries
- [2026-W44](docs/changelog/2026-W44.md): 2026-10-26 to 2026-11-01, 2 entries
<!-- changelog-archive: end -->

## 2026-12-07 - File cache read-ahead: rerun with the out-of-memory killer

- Tested: this branch at 0cac44feb55 (main with #4944 merged, plus the
  read-ahead), built with `scripts/build-locked.sh`, one boot in QEMU (KVM,
  12 CPUs, 4 GB, Lavapipe), `scripts/speed2-measure.py --label
  readahead-4891-r3`. Another session's QEMU ran on the host at the same
  time, so the times are slower than on 6 Dec and are not compared. Not the
  reference machine.
- Sign in, the program launches, Tracker and both 1 GB copies went through;
  app_server stayed team 136.
- Cold copy: 112.2 s plus 0.5 s fsync. The read-ahead started 8,193 reads
  of 262,170 pages, the whole file, as on 6 Dec. Warm copy: 21.2 s plus
  7.3 s fsync, with 5 read-ahead reads of 44 pages (the file was cached).
- `app_quit_stress` did not get through, and the run stopped there
  ("speed2 did not finish"). Zero-fill faults rose by about 810,000 pages
  (about 3.2 GB of anonymous memory) while the read-ahead did about 300
  reads. The out-of-memory killer of #4944 then closed 86 teams in about
  290 s, the largest first: Tracker (34 MB), Deskbar, net_server,
  package_daemon, the servers, `app_quit_stress` itself, and the restarted
  servers again. None of them held the memory: the largest closable team
  had 34 MB. The kernel did not stop this time, but at about 943 s a
  Lavapipe thread (thread 187) crashed with a segment violation.
- Not proven: which team held the 3.2 GB. The killer only looks at teams
  it may close, so a protected team (app_server, registrar, input_server,
  ...) is not in its log. That app_server grows under the `--blocker`
  picture draw, as on 4 Dec, fits these numbers but was not measured.
- Found with it: `app_quit_stress` counted a client that could not start
  (`load_image` failed for lack of memory) as nothing, and printed PASS
  with 1 team on 6 Dec. A failed start is now a FAIL, and the line says
  how many of the launched teams finished and the first error.
- Log: `generated/speed2/readahead-4891-r3/` (not in git).

## 2026-12-07 - Kernel: running out of memory closes one program, not the whole system

- **Problem:** in a QEMU run of `scripts/speed2-measure.py` (PR #4891), `app_quit_stress` filled the guest's memory (about 1 GB of anonymous memory in 30 s). The kernel then stopped with `PANIC: vm_soft_fault: failed to allocate mapping object` in a Lavapipe thread of app_server. Haiku added that panic on purpose (`f554fbe3e6e`, Feb 2025): the mapping memory should have been reserved before, so a failure there counts as an accounting error. Haiku `master` still panics there.
- **Cause (accounting gap):** the mapping objects (`vm_page_mapping`, 48 bytes per mapped page) come from the slab at system priority, also for user memory. User allocations stop 2 MB above the end; the system reserve is 512 KB. Mapping 1 GB of user memory takes about 12 MB of objects that nobody reserved, so a team that uses all user memory drives the system reserve to zero.
- **What changed** (`distro/kernel/src/system/kernel/vm/vm.cpp`, new `headers/private/kernel/r5_oom.h`, copied `system_info.cpp`, `vm/vm_page.cpp` and `vm/VMAddressSpace.h`; R5 snippets, MIT):
  - **Reserve:** user allocations leave room for one mapping object per physical page (about 1.2 % of memory; boot line `vm_init: … KB kept from user memory for page mappings`).
  - **Wait and try again instead of the panic:** a fault without memory returns `B_NO_MEMORY`; `vm_page_fault()` waits, holding no locks, at most 10 s in total for the low resource manager and the out-of-memory killer, and tries again. Also for kernel faults: a kernel fault without a fault handler panics only after that wait. Callers that wire pages wait in `vm_soft_fault()` with one 10 s deadline of their own and never reach the wait in `vm_page_fault()`.
  - **A closed team can exit:** user faults, caught user copies and wiring callers reserve their pages with the new `r5_vm_page_reserve_pages_killable()` (`vm_page.cpp`): the wait for free pages ends when the thread is being killed, and nothing stays reserved. A user thread killed while it waits returns without SIGSEGV, so no crash report. Other callers of `vm_page_reserve_pages()` keep the uninterruptible wait and never see a failed reservation.
  - **Reservations wait too:** a program's reservation that may wait (an area created or grown, so `malloc()`, and `fork()`) used to fail after about 1 s; at user priority it now asks the killer and waits like a fault, at most 10 s more, and stops when its thread is being killed. A reservation larger than all the killer could ever free (free memory plus what the teams it may close use) is refused at once, so a huge request never gets another team closed. Found in QEMU run 13: app_server's Lavapipe aborted on a failed `malloc()` before the killer acted, and the test shell quit on a failed `fork()`.
  - **Out-of-memory killer** (kernel thread): when a fault or a reservation has waited 1 s, or reservable memory (the commit) stayed critical for 3 s, it closes the team with the most committed anonymous memory. Few free pages alone do not count, because the page daemon frees those from the cache (a large file copy). Each RAM cache in an area's chain counts with its commitment divided by its users, so memory shared after `fork()` is split between parent and child. Never closed: the kernel team, and app_server, registrar, launch_daemon, Login, input_server and debug_server when they run as root (a person's program with one of those names is not protected). Tracker and Deskbar may be closed; launch_daemon restarts them. The killer takes no lock that a waiting fault can hold: spinlocks for the team list and `kill_team()`, a 100 ms timeout on the address-space lock, `TryLock()` on caches. After a close it waits up to 10 s until that team and its address space are gone, then drops older requests (QEMU run 3 closed Deskbar as well, on a request made before oom_hog's memory was free). One syslog line per close (`R5 out of memory: …; closed team <id> "<name>" with <n> KB committed anonymous memory`).
  - **Notification:** one syslog line per step (`R5 out of memory notice: team <id> passed to the notification server: <result>` from the registrar, `… showing "<name>": <result>` from the notification server). The kernel adds `r5:out_of_memory`, the name and the memory to the existing `B_TEAM_DELETED` system message of that team. The registrar, which already watches those, adds the application's file and passes it on to the notification server on its own thread. The notification server shows "*Name* was closed because the computer ran out of memory." (`B_TRANSLATE`, localized application name and icon). Chosen because the kernel already publishes team deletion to user space and both services already exist; no new system call. The notification server runs on demand, so the registrar's message also starts it.
- **Review (Ultron) fixed in the same change:** protection by name alone (now also uid 0; the image path is filled from user space and its lock is held across allocations, so it is not used); a trigger on free pages alone (now the commit only); a closed team stuck waiting for pages (now killable); memory shared after `fork()` counted for the parent only (now split). My earlier note that a wiring fault could wait 20 s was wrong: it never reaches the second wait.
- **Why R5 differs from upstream:** `docs/KERNEL.md`, section "Out of memory".
- **Limits:** with swap on (the default: automatic), the killer acts only once RAM and swap are full, so the desktop can be slow for minutes first (QEMU run 8, two programs filling memory: about 3 minutes; follow-up #4948). A thread of a closed team that waits for pages in another kernel path (an area created fully locked, a file read through the file cache) still waits until the page daemon frees pages, as in Haiku.
- **Tested (7 Dec 2026, WSL, AMD64):** whole build with `scripts/build-locked.sh` from this worktree, jam and Mesa exit 0. QEMU/KVM, 2 GB, 4 CPUs, on a private copy of the image (not `scripts/run-qemu-r5.sh`), driven by `scripts/oom-measure.py`: `oom_hog` (`distro/tests/kernel`) maps 64 MB blocks with `MAP_NORESERVE` and touches every page until memory runs out. Run 3 failed: the killer closed `oom_hog` and then Deskbar, because a team leaves the team table before its areas are deleted; fixed (the killer also waits for the address space). Runs 4, 5 and 6 passed: one team closed (`oom_hog`, about 1.1 to 1.2 GB), no panic, app_server and registrar kept their team, Tracker, Deskbar and notification_server still ran. Runs 4 and 5 took one screenshot after the hog had ended and showed no notification; the registrar and the notification server now log one syslog line each (`R5 out of memory notice: …`), which showed both steps succeeded. Run 6 took a screenshot every second: the notification "oom_hog was closed because the computer ran out of memory." (group System, title Out of memory) is on the signed-in person's desktop from about 3 s after the close for about 7 s. Swap was on (automatic) in those runs. Runs 7 to 17 (two programs filling memory, swap on and off, Dutch) found two more problems, both fixed: a program asking for memory while another filled it got an error before the killer acted (app_server's Lavapipe aborted on a failed `malloc()`, the test shell quit on a failed `fork()`), and the test shell itself forked while memory was full. Final runs on one build from `fdff25ebfd1` (7 Dec 2026), all PASS: two programs, swap off, twice (runs 18 and 19: both closed one after the other, 2.5 s and 2.1 s apart, two notifications, nothing else closed, no crash, app_server and registrar kept their team; the slowest reservation that waited took 314 ms, of which 0 ms the walk over the teams); two programs, swap on (run 20: closed after 40 s and 66 s); one request for 64 GB (run 21: refused after 124 ms, `refused at once` in the syslog, no team closed); Dutch (run 22: "Geheugen vol" and "oom_hog is gesloten omdat de computer geen geheugen meer had." under the group "Systeem", from a test catalog made from `nl.po` with the drafts; `nl.po` itself stays a draft until a person checks it). Run 7 lost the whole session after sign-in; no syslog was kept, and it matches a sign-in problem seen on `main` without this change. Not tested on hardware.

## 2026-12-07 - Disks: USB sticks belong to the person who is signed in (#4946)

- **Problem:** since the administrator moved off uid 0 (build 10007), nobody signed in could write to a FAT USB stick. FAT keeps no owners, so the FAT driver gave the whole volume to whoever mounted it (`pm_uid = geteuid()`), with write permission for the owner only (`rwxr-xr-x`). The mount_server runs as uid 0, so every stick was root's. The Tracker work in #4934 found it (its tests O1 and O4 could not run). exFAT and NTFS were already writable for everyone, but showed root as owner.
- **What changed:**
  - **fat, exfat** (`distro/kernel/.../fat/kernel_interface.cpp`, `exfat/Volume.*`, `Inode.h`, `kernel_interface.cpp`, `exfat_vfs.cpp`): the mount arguments may name the owner, `uid <n> gid <n>` (driver settings syntax). Only a uid 0 mounter may name one; anyone else still gets the volume as their own. uid 0 may hand a mounted volume to another person by changing the owner (only uid and gid) of its root directory; FAT refused any change of the root before. exFAT's modes stay as they were (writable for everyone); only the owner it reports changes.
  - **mount_server** (`distro/smb/src/servers/mount/AutoMounter.*`, R5 snippets): a FAT or exFAT volume on removable media, a USB disk or a memory card, and never on the disk R5 started from, is mounted for the person named in `/boot/system/settings/r5-desktop-session` (root-owned, not writable by others), like udisks on Linux with `uid=` and `gid=`. All three mount paths use it: automount, the restore at start, and Tracker's mount menu. The mount_server watches Login's two session files (node monitor on the settings folder and on the session file). At Sign in, a switch and a log out, a stick that belongs to root or to someone no longer in `r5-desktop-sessions` goes to the person on screen. A stick of a person who is still signed in stays theirs after a switch. Internal disks stay root's, as before.
  - **app_server** (`Desktop.cpp`, `r5_is_shared_ui_service()`): the mount_server's alerts ("Mount read/write?", unmount errors) follow the shown desktop, like the print_server's, with the same binary and parent check. Before, they stayed on the desktop that was shown when the mount_server first opened a window.
- **Design choices (made without the owner, the safest of the options):** owner-only write on FAT, as on Linux, rather than writable for everyone; a stick does not change owner on a switch while its owner is still signed in; only removable FAT and exFAT, not internal partitions (an EFI partition stays root's) and not BFS, which keeps its own owners.
- **Mistake found by the second test round, fixed:** an exFAT stick was mounted as root's. The mount_server compared the partition's content type with `kPartitionTypeEXFAT` ("exFAT File System") with `strcmp`, but the exFAT module calls itself "ExFAT File System". The comparison is now case-insensitive (`strcasecmp`), for FAT too.
- **Tested (QEMU/KVM, AMD64, one whole build with `scripts/build-locked.sh` after the exFAT fix, `scripts/qemu-mount-owner.py`, 34 checks, 0 failures):** four FAT16 sticks made with mtools and one exFAT stick made with mkfs.exfat, plugged in with QMP as removable usb-storage while the system runs; the "Mount read/write" button pressed with real keys. Sign in, Switch user and Log out are done on the screen, the way a person does it: a click on the account card on Sign in, the password typed, a click on the Deskbar menu and its Switch user or Log out item, Return on the log out alert. (1) STICKA plugged in at the first start (nobody signed in): root's. (2) Try R5 signs in `user` (uid 1001): STICKA goes to 1001; create, rename, mkdir, rmdir and delete succeed in user's own session. (3) exFAT STICKD and FAT STICKB plugged in while user is on screen: both 1001's, the five operations succeed on exFAT. (4) A standard account `nicky` (uid 1000) is added and guest turned on through Login's admin port (`distro/tests/login/account_fixture`, as Users & Accounts does). (5) user picks Switch user, nicky signs in on Sign in, and nicky's own session runs as uid 1000 while user stays signed in: STICKA, STICKB and STICKD stay 1001's, nicky cannot write to STICKA; STICKC plugged in now is nicky's, the five operations succeed in her session, and the hidden user cannot write to it. The "Mount read/write?" alert appeared on nicky's desktop. (6) nicky switches back, user signs in again and logs out (the alert on user's desktop): at Sign in STICKA stays 1001's. (7) nicky signs in: STICKA, STICKB and exFAT STICKD go to nicky, and she can write to STICKA. (8) nicky switches, guest signs in on Sign in (uid 1999): STICKE plugged in is guest's (its alert on the guest desktop); guest can write to it and not to nicky's STICKC; guest picks "Log out Guest and delete files" and confirms; nicky signs in and STICKE is hers, and she can write to it. (9) `/boot` stays uid 0, mode 755.
- **Via su:** Login wipes the guest home at every guest sign in, so the test cannot plant a script there. The guest's file operations in (8) ran in a helper the test started as uid 1999 with `su guest` after the real guest sign in. The guest's sign in and log out themselves went through Sign in and the Deskbar menu.
- **Not tested:** a memory card, a USB disk that reports non-removable media, Tracker's mount menu, real hardware.
- **Limits:** QEMU's usb-storage reports non-removable media by default; the mount_server then does not automount it (Haiku behavior, unchanged); Tracker's mount menu still mounts it for the person (by the `/dev/disk/usb/` path; not tested). A stick mounted by one person and still signed in is read-only for a second person after a switch, until the first one logs out. NTFS is unchanged (writable for everyone, owner root).

## 2026-12-06 - File cache read-ahead: QEMU rerun after the review fixes

- Tested: this branch (head f5fdd3e89df: main with the compositor fix #4936,
  plus the #4932 fixes F2 to F8), built with `scripts/build-locked.sh`, one
  boot in QEMU (KVM, 12 CPUs, 4 GB, Lavapipe) with `r5_speed_stats true`,
  `scripts/speed2-measure.py`. Not the reference machine.
- Sign in went through. app_server stayed team 133 through the launches,
  Tracker, both 1 GB copies and `app_quit_stress`.
- Cold copy (a 1 GB file the host wrote before the boot, so read from the
  disk): 39.6 s, plus 1.3 s fsync. In that copy the read-ahead started 8,193
  reads of 262,170 pages in all, which is the whole file (262,144 pages).
- Warm copy (a 1 GB file the guest had just written): 3.5 s, plus 7.3 s
  fsync. The file was in the cache: 5 read-ahead reads, 44 pages.
- There is no run of the same image without the read-ahead, so these times
  say nothing about a speed-up, and none is claimed.
- `app_quit_stress` did not get through: in 30 s the zero-fill faults rose
  by about 240,000 pages (about 1 GB of anonymous memory, while the read-ahead
  did 19 reads), a client failed to start ("Failed to reserve 4096 bytes of
  RAM", `malloc_init mmap1 failed`), and the kernel stopped in
  `vm_soft_fault: failed to allocate mapping object` on a Lavapipe thread.
  The tool printed PASS with only 1 team, which is wrong. `window_stress` did
  not run. That memory is committed anonymous memory, which cached file
  pages do not count against; whether the read-ahead plays any part was not
  tested.
- Log: `generated/speed2/readahead-4891-r2/serial.log` (not in git).

## 2026-12-06 - File cache read-ahead: fixes from review #4932 (F2 to F8)

- Problem: the review of #4891 (`docs/reviews/READAHEAD-4891-2026-12.md`)
  found that the read-ahead, which now uses Haiku's `PrecacheIO` path on
  every sequential read, brings out old errors in that path, plus smaller
  gaps in the R5 code and the test script.
- F2: `PrecacheIO::IOFinished()` ignored the status and rounded a short read
  up, so a failed or cut read left zero-filled pages in the cache as file
  data. A failed read now counts no bytes, and a partly read page is kept
  (rest zeroed) only when that rest lies past the end of the file.
- F3: the end of the file is read under the cache lock and the byte count is
  clamped to it before the pages are counted, also when a truncate put it
  below the request. The prefetch loop clamps each read to the current end
  under the cache lock before it allocates pages. A page whose `busy_io` was
  cleared is freed before it would be zeroed.
- F4: no read-ahead and no prefetch read go into a cache that
  `file_cache_disable()` turned off; checked under the cache lock.
- F5: one CPU prints the "R5 speed" line (`atomic_test_and_set64()` on the
  report time); `sPageFaults` is read atomically; the unused
  `r5_speed_stats_on()` is gone.
- F6: when the prefetch gives up for want of pages or because the cache was
  disabled, `r5_ahead_end` goes back, so the next read tries again.
  `file_cache_set_size()` clamps `r5_ahead_end` to the new size. The
  read-ahead has its own loop, `r5_read_ahead_runs()`: it reserves exactly
  the pages of one run of missing pages, without the cache lock and without
  waiting, checks the run again under the lock, and gives every reserved
  page to the read or back before the read starts, so no reserved page is
  held while packagefs reads synchronously.
- End of file (review, question 1): the end of a prefetch request is taken
  before its offset is rounded down to a page, so a request that does not
  start on a page boundary reaches its last page.
- F7: the R5 snippets no longer wrap unchanged Haiku lines in
  `r5_prefetch_vnode()`; the disk-fault counter in `vm.cpp` has the
  indentation of its block; `r5_speed_stats_init()` and
  `r5_read_ahead_counts()` are declared in the new private header
  `r5_speed_stats.h` (copied by `apply-kernel-bugs.py`).
- F8: `speed2-measure.py` takes its WSL folder from `R5_WSL_BASE` (default
  as before), removes its whole work folder unless `--keep`, and removes the
  1 GB temporary file also when `bfs_shell` fails.
- F1 (the compositor) was fixed on main in #4936, which this branch now has.
- Limits: not built and not booted yet. No speed-up is claimed.

## 2026-12-06 - File cache read-ahead: review fixes, and a QEMU run that stopped at Sign in

- Problem: a desk review of the read-ahead (#4891) after the merge with main
  found three gaps. `cache_prefetch_vnode()` does nothing once 2/3 of a file
  is cached (Haiku's rule for the mmap prefetch), so a file read from start to
  end lost its read-ahead for the last third. The page reservation could wait
  for free pages. The read-ahead line came only on every 256th call, so the
  last count often never reached the syslog.
- Changed: the body of `cache_prefetch_vnode()` is now `r5_prefetch_vnode()`
  in `distro/kernel/src/system/kernel/cache/file_cache.cpp`. The read-ahead
  calls it without the 2/3 rule and with `vm_page_try_reserve_pages()`, so it
  gives up instead of waiting. `cache_prefetch_vnode()` keeps Haiku's
  behaviour. The read-ahead counters (calls that started a read, pages asked
  from the disk) are part of the "R5 speed: faults" line that `vm.cpp` prints
  at most every 30 s.
- Correction to the 4 Dec entry: packagefs does use the file cache for file
  contents (`PackageFile::DataAccessor`), so the read-ahead also applies to
  files read from packages. packagefs reads synchronously in its io hook, so
  there the read-ahead decompresses up to 128 KiB in the reading thread. The
  locking was checked for BFS, FAT, exFAT, NTFS, iso9660, UDF, ext2, btrfs,
  nfs4 and packagefs: none holds a node lock around `file_cache_read()` that
  its io hook takes again, beyond what Haiku's own synchronous path already
  nests (nfs4).
- Test tools: `speed2-measure.py` puts a 1 GB file on the data disk before the
  boot, so one copy reads from the disk and not from the cache, and plants
  `app_quit_stress` and `window_stress`. `speed2-guest.sh` logs the app_server
  team after each phase and the counters before and after the copies.
- Tested: built with `scripts/build-locked.sh` (merge with main 394604ff865).
  QEMU KVM, 12 CPUs, 4 GB, two boots of the same image with
  `r5_speed_stats true`. Both boots stopped at Sign in: app_server stopped in
  the debugger with "reference count is negative" in the compositor
  (boot 1 `Compositor::_WaitComposeSlot` from `Desktop::Deactivate` on the
  desktop switch, boot 2 `Compositor::_EndSplash` on the compose thread). The
  app_server team did not change, but the desktop froze, and the guest script
  hung at its first app_server call. That is not the #3933 path, and the file
  cache is not on it. Read-ahead during the boot and Sign in: 517 reads,
  about 9,380 pages (about 37 MB), in both boots.
- Limits: the 1 GB copies, `app_quit_stress` and `window_stress` did not run,
  so there is no copy time and no speed-up is claimed. Not checked whether
  main without the read-ahead hits the same compositor error. Not run on the
  reference machine. ARM64 and RISC-V not built. After the hard stop of boot
  1, boot 2 logged two BFS index warnings ("Could not find value in index").

## 2026-12-04 - File cache reads ahead on a sequential read

- Problem: a sequential read filled only the pages the caller asked for.
  `cache_prefetch_vnode()` added the size to the offset in a signed `off_t`,
  so a size of `~0UL` wrapped and was never clamped to the file.
- What changed: `file_cache_read()` remembers in `file_cache_ref` where the
  last read of the file ended (`r5_next_read`) and how far the read-ahead has
  gone (`r5_ahead_end`). A read that continues the previous one and crosses
  into the last half of that window starts an asynchronous read of the next
  128 KiB. A file read in small pieces costs one read-ahead per 128 KiB, not
  one per read. The read-ahead runs after `cache_io()` returns, with no cache
  lock and no page reservation held, and is skipped when free pages are
  already low. The prefetch size is clamped to the bytes left in the file
  before it is rounded to pages. `r5_speed_stats` counts disk, zero and
  copy-on-write faults, and the read-ahead calls. It is off unless the kernel
  settings say `r5_speed_stats true`. The file is read once when the file
  cache finishes init, not on the fault path. `scripts/speed2-measure.py` is
  the QEMU timing run. `launch_speedup` stays out of the image: Haiku removed
  it in 2006 because it reads whole files while the program waits, and it
  does not link (`node_ref` is in `libbe`).
- First read: no read-ahead on the first read of a file, also not at offset
  0. Tracker, the MIME sniffer and the icon code open many files and read only
  the first few KiB. A 128 KiB read-ahead for each would multiply the disk
  reads when a big folder opens. A file that is read on gets its read-ahead
  from the second read in a row. One large first read needs none.
- Review fixes (same day, before merge): the first version started the
  read-ahead inside `do_cache_io()` after every sequential read, so each small
  read reserved pages and called `vfs_get_vnode_cache()` even when the next
  128 KiB was already cached. It unlocked the cache in the middle of that
  function while its own page reservation was still held. It used
  `last_access`, which starts at 0 and is only updated when a read misses the
  cache, so the first read at offset 0 counted as sequential and cached reads
  stopped counting. The R5 lines in `file_cache.cpp` and `vm.cpp` were not all
  inside SPDX snippets.
- Tested (QEMU, KVM, host CPU, 12 CPUs, 4 GB, `scripts/speed2-measure.py`,
  one `scripts/build-locked.sh` build with this branch and the Tracker
  directory batch, and one of the base `d7eaa88`): the base booted twice and
  ran the whole guest script (three programs started and quit twice, 1000
  files made, walked and copied, two Tracker windows on them opened and
  closed, StyledEdit opened and closed three more times); `app_server` stayed
  up both times. This branch booted once, counted 12800 read-aheads, and then
  `app_server` stopped in the debugger shortly after the desktop came up:
  `double free` in `BTokenSpace::RemoveToken()` from `remove_view_tokens()`
  in the `ServerWindow` destructor. That is the open app_server bug GitHub
  #3933 (Haiku #20293, double free when windows close), the same place as the
  first boot of the first version. No path from the read-ahead to that heap
  error was found: the read-ahead uses the `PrecacheIO` path that mmap
  prefetch already uses, and `app_server` and `libbe` load from packagefs,
  which does not use the file cache. Two crashes with read-ahead against two
  clean boots without it is not proof either way; it may only change the
  timing of the window race.
- Limits: not run on the reference machine. The 1 GB file copy did not run
  (the guest script's mount check used `mount`, which does not list volumes
  here, and the test account could not write to the data disk; both are fixed
  in the scripts, not re-run). No before/after speed number. ARM64 and RISC-V
  were not built.
- Test scripts: `speed2-guest.sh` finds the data disk through `speed2
  volumes`, closes the two Tracker windows, opens and closes StyledEdit three
  more times, and reports app_server lines from the syslog and whether
  `app_server` still runs. The mount job makes the data disk writable for the
  test account.
