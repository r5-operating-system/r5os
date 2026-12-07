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

## 2026-12-06 - Tracker: all 32 findings of the outside review of #4934 (#4935)

- **Problem:** the outside review of draft PR #4934 (`docs/reviews/TRACKER-4934-2026-12.md`, PR #4935) found 32 points: 4 that lose files, 2 that can crash or hang, 2 slow ones, 17 wrong results and 7 small ones. Several were #4931 findings whose fix was not complete. All are fixed here; none is marked "not a bug".
- **Data loss:**
  - **F1** fixed: after a move under another name (Keep both, or a name Trash chose), the undo step points at the item where it really is now (`Undo::SetTarget()`), so Undo moves the moved file back and leaves the file that was already there alone (#4931 D2).
  - **F2** fixed: `CopyFolder()` reports whether it really made the folder or merged into it; a folder the copy did not make is not in the undo step, so Undo never moves someone else's folder to the Trash (#4931 A1, D1).
  - **F3** fixed: the same `SetTarget()` records the Trash each item really went to, also when the selection holds files from two disks, so Undo takes each item from its own disk's Trash and never a file with the same name from another one (#4931 D2).
  - **O1** fixed: a link that replaces a file is made under a temporary name first and takes the file's name only once it exists; on a disk without links (FAT, exFAT) the file stays and an alert says the link could not be made (#4931 B2).
- **Crash or hang:**
  - **S2** fixed: the Settings page sends the grid change to Tracker with a one-second timeout, so a Tracker that takes no messages does not hold up the Settings window. Plausible in the review.
  - **Q2** fixed: Quick Preview keeps the threads that read a file and waits for them before the program ends, so no decoder runs while the kits go away. Plausible in the review.
- **Slow:**
  - **G3** fixed: the free grid spot is found through a map of grid cells (`GridCells`): a spot is checked against the icons in its own cells only. Aligning a window, a drop of many icons and a move in a window fill the map once.
  - **Q3** fixed: Quick Preview reads and translates text in its loading thread; the window only puts the result in place, so a large text or a slow disk does not freeze it.
- **Wrong result:**
  - **F4** fixed: Undo of a move to another disk puts the item in place only when the move back finished (the item is gone from where it was); a half copy stays in a visible "copy" folder next to its place and the alert lists the item.
  - **F5** fixed: a copy, move or delete waits in the disk queue before it counts the files and checks the free space, so a second job on the same stick no longer fails the free-space check or reads the stick while the first job runs. Duplicate jobs no longer queue under a disk that does not exist, so two of them on two disks run at once (#4931 A20).
  - **F6** fixed: a disk that is unmounted from anywhere (Deskbar, DriveSetup, Terminal) stops its folder counts and drops its sizes, not only an unmount from Tracker (#4931 A14).
  - **F7** fixed: a read error in a folder of the Desktop is kept also when the folder's reader ends with no entries, so the Desktop says that not all items could be read (#4931 C2).
  - **O2** fixed: a pattern with many `#` gets at most 16 digits, so the number always fits.
  - **O3** fixed: Enter on the unchanged name numbers the files with that name ("Holiday 1", "Holiday 2"); leaving the field still changes nothing.
  - **O4** fixed: a rename that only changes the case goes through a free temporary name, so FAT and exFAT take it; if the last step fails, the old name comes back. Plausible in the review; the guest script tries it on a FAT disk image.
  - **O5** fixed: inside a merged folder, a file against a folder with the same name gets the Keep both name instead of failing (#4931 D3, the other way round).
  - **G1** fixed: turning Align to grid on places icons that have no place yet too, so no icon drops out of the window while a folder is still being read.
  - **G2** fixed: when no spot is free near the drop, the icon takes the first free spot row by row inside the window width (on the Desktop: on the screen, not under the Deskbar); only a full Desktop puts it on another icon, still on the screen. In a window the search no longer runs past the right edge.
  - **G4** fixed: Move to and Copy to into a closed folder no longer place the icons by the source window's free spots.
  - **G5** fixed: a clipping dropped with Align to grid on takes the nearest free spot instead of the nearest spot.
  - **S1** fixed: the Settings page applies Tracker's grid and the Deskbar each on their own; one that is not running neither stops nor rolls back the other.
  - **Q1** fixed: Quick Preview opens on the screen of the Tracker window it came from, and on its left side when the right side has no room.
  - **Q4** fixed: a picture with transparent parts is drawn over its frame instead of cutting through it.
  - **Q5** fixed: when the window closes, the application stops sending files to it before it goes, and files already on their way open a new window. Plausible in the review.
  - **R1** fixed: this changelog lists every finding id of #4931 and #4935, and claims no test before the run.
- **Small:**
  - **F8** fixed: Empty Trash empties only the disks it waited for in the queue (#4931 A21).
  - **F9** fixed: Get info counts a folder in file sizes, as List view does, plus a block for each item for the estimate before a copy (#4931 A18).
  - **O6** fixed: (a) the "File already there" question only stops on Stop; Pause takes effect after the answer (`BStatusWindow::CheckCanceled()`, #4931 A22). (b) The rename hint has its own line for one file and for no file.
  - **G6** fixed: a closed window stops watching the grid settings.
  - **S3** fixed: Settings search finds the page with "icons", "grid" and "arrange".
  - **Q6** fixed: a very small window draws no picture instead of an upside-down one.
  - **R2** fixed: the new snippet in `Tracker.cpp` names "R5 Operating System Contributors".
- **Second check of these fixes (Gemini, PR #4938):** 29 confirmed fixed, none missing. Fixed after it:
  - **O4** completed: undo and redo of a rename, and renaming a single file, use the same case-only rename as renaming many (`FSRenameEntry()` in `FSUndoRedo.cpp`, one helper for all three); a single rename no longer says the name is taken when it is the file itself.
  - **N1** not a bug as described (the load thread and the window are in one team, so the result is handed over directly, with no port size limit). The path where the result cannot be sent is safe now anyway: the thread sends a short answer, the window then shows the file's icon, and a load thread that ended without an answer no longer blocks the next file.
  - **N2** fixed: an empty text file is shown as an empty text, not as an icon.
  - **N3** fixed: closing Quick Preview no longer waits for the application while it holds the window's lock; the application answers with a message, and the files that were on their way still come first.
- **Test additions:** `scripts/tracker-grid-guest.sh` now also does Keep both on a move to a second disk and Undo (F1, F4), a merge into a folder on that disk and Undo (F2, F4), Trash from two disks with a decoy of the same name and Undo (F3), a link that replaces a file on a FAT disk (O1), a case-only rename on FAT (O4), and a drop of 500 icons into another window with Align to grid on (G3). `scripts/trcopy.cpp` got `link` and `ping`.
- **Tested:** each changed source file cross-compiled on its own with `-Wall -Werror`, and `trcopy` built. No image built, not booted, no QEMU run yet.
- **Not tested:** everything at run time, until the QEMU run. Two screens (Q1) and the timing races (S2, Q2, Q5) are not covered by the guest script.

## 2026-12-06 - Tracker: file operations, all 36 findings of review #4931

- **Problem:** the review of Tracker's file operations (`docs/reviews/TRACKER-FILEOPS-2026-12.md`, PR #4931) found 36 points in #4915, #4648, #4893 and the code around them: 7 that lose files, 2 crashes, 12 wrong results and 15 small ones. Many were already in Haiku. All are fixed here, the Haiku ones too, in R5 snippets.
- **Data loss:**
  - **D1** fixed: Undo of a copy took every name of the original list, also a file the person kept with Skip or Stop, and deleted it for good. An undo step now holds only what was really copied or moved (`Undo::SetDone()`, `UndoItem::Prune()`); with nothing done there is no undo step. Undo of a copy moves the copies to the Trash instead of deleting them.
  - **D2** fixed: Undo of a move had the same list; it now holds only what was moved, under the name it got (Keep both, Trash), so a skipped original is not touched. Undo puts each item back at its own place under its own name (`FSMoveBack()`): a folder that is gone meanwhile is made again, a name taken meanwhile gets " copy", an item on another disk goes back through the copy engine via a folder of its own, and one alert lists what could not be put back.
  - **A1** fixed: a folder merged into one that was already there is not in the undo step, so Undo never removes the person's folder. What the merge put into it (files, and folders that were new there) is recorded one by one (`Undo::AddCreated()`): Undo of a copy moves those to the Trash, Undo of a move puts them back where they came from.
  - **A2** fixed: "Do the same for the other N files" counts only a file against a file, is off by default, and Enter means Keep both. A "for all" answer at the top does not reach the files inside merged folders; those ask on their own. The design text (section 3c of `docs/design/TRACKER-2027.md`) says the same now.
  - **A3** fixed: a folder that goes to the Trash keeps the free name Trash chose ("Photos copy") and is never merged into a folder that is already there (`RecursiveMove()` takes the new name).
  - **B1** fixed: moving a folder to another disk no longer deletes a subfolder after its copy; the inner copy removes it only when all of it was copied, and a file that came in meanwhile stays with its folder. Every item that was copied but could not be removed from its old place is listed in one alert at the end of the job.
  - **B2** fixed: Replace no longer removes the old file first. A copy goes to a temporary name and replaces the old file only when it is complete; a move on the same disk replaces it in the rename itself; a failed copy or move keeps the old file.
- **Crash:**
  - **A9** fixed: renaming many files keeps its state per window, under a lock.
  - **A17** fixed: Tracker stops the folder-size thread and waits for it before it quits; the thread posts through `be_app_messenger`.
- **Wrong result:**
  - **A4** fixed: renaming many files happens only on Enter, and not when the name is unchanged; clicking elsewhere changes nothing.
  - **A5** fixed: each file gets the checks of a single rename (Desktop, localized and virtual folders, read-only disks are left out; a well-known folder asks once).
  - **A6** fixed: a name that is too long is not tried, only real renames go into the undo step, and one alert lists the files that were not renamed.
  - **A7** fixed: a file's own name (also in another case on FAT) does not count as taken; the case-only rename itself is #4935 O4. Plausible in the review; not tested on a FAT stick.
  - **A10** fixed: a name with "/" is refused, for one file and for many.
  - **A11** fixed: a folder that cannot be read makes the folder size "–" and Get info "Error calculating folder size.", never a partial sum. The estimate before a copy goes on past such a folder (only Stop ends it); the copy itself reports the folder.
  - **A12** fixed: a folder size and Get info no longer count another disk mounted inside. Plausible in the review; not checked with a real mount point.
  - **A13** fixed: a file removed while it is counted is left out instead of failing the count.
  - **A15** fixed: a change forgets the size of the folder and of every folder above it; a queued count finds the folder again by its node, so a renamed folder is still counted.
  - **A20** fixed: a job waits in the copy queue before it counts the files and checks the free space (completed by #4935 F5), and the clashes are counted again after the wait.
  - **B3** fixed: an attribute that is too large or has a name the target disk does not take is left out, the data is copied, and the job says so once at the end. Plausible in the review; not tested on NTFS or ext2.
  - **B5** fixed: when a moved file was copied but its original could not be removed, the alert at the end of the job lists it (the same list as B1, also for files inside folders).
- **Small:**
  - **A8** fixed: the hint line and Enter use the same list of new names, taken numbers included.
  - **A14** fixed: a folder count keeps only one folder open, and only while it reads the names, so it never keeps a disk busy; an unmount from Tracker also stops the count on that disk first.
  - **A16** fixed: the folder-size notice and the thumbnail notice go to every window without taking its lock; each window finds the pose itself.
  - **A18** fixed: a folder size is the sum of its files' sizes in bytes, as a file's size is shown, so the count line adds like with like.
  - **A19** fixed: whether a disk's folders are counted is decided once per disk; network file systems are found by `B_FS_IS_SHARED` and one documented table.
  - **A21** fixed: every delete waits in the copy queue for a copy on the same disk; the undo of a new file or folder now deletes in its own thread, so no window waits. Empty Trash waits only for the disks whose Trash holds something.
  - **A22** fixed: the "File already there" question answers Stop by itself when its copy is stopped (Tracker quits, log out).
  - **A23** fixed: Replace replaces only the file the question showed (its node); Keep both never overwrites.
  - **B4** fixed: the copy opens its file with `O_EXCL`, and a failed copy removes only the file it made.
  - **B6** fixed: Tracker asks the copy jobs first and saves the window list only when it really quits; a canceled shutdown turns window saving back on.
  - **C1** fixed: a broken directory record ends the read with `B_BAD_DATA` and a syslog line with the file system name.
  - **C2** fixed: a read error in the middle of a folder is kept, and the window says that not all items could be read. On the Desktop, which reads several folders, an error in one is kept while the others are still read.
  - **C3** not a bug in the code: the review asked for a test on other file systems. FAT, exFAT, NTFS, ISO 9660, UDF, ext2, ramfs and network shares are not tested in this round.
  - **D3** fixed: the file-against-folder guard (`moveMode != kCreateRelativeLink` was a typo in Haiku) works again. Inside a merged folder, a folder against a file no longer removes the file without a question: the folder gets the Keep both name.
  - **D4** fixed: a merged folder on the same disk checks that the target opens, reports every failed move, and keeps a source folder that still holds skipped files.
  - `DiskQueue` no longer repeats the value of `kUserCanceled`; it returns `B_CANCELED`.
- **Completed by #4935:** the outside review of this work found that D1, D2, A1, A7, A14, A18, A20, A21, A22, B2, C2 and D3 needed more; the entry above lists what was added (F1 to F9, O1, O4 to O6).
- **Tested:** each changed source file cross-compiled on its own with `-Wall -Werror`. No image built, not booted, no QEMU run yet.
- **Mistakes:** in the first pass eight findings (A1, A11, A14, A16, D2, B1, A21, C2) got a smaller fix than the finding asked, without asking the owner; the owner caught it and they are now fixed in full. Two self-reviews before the build then found six more: undo of a move to another disk could rename an unrelated file with the same name, a file inside a moved folder that could not be removed stayed in both places without a word, B5 gave one alert per file, a folder-size change walked the disk even with nothing counted, a comment line was too long, and two changed Haiku lines were outside an R5 snippet. All fixed before the build.

## 2026-12-06 - Tracker - icons on a grid, and Quick Preview like the mockup

- **Problem:** Tracker's icon grid was only used by "Clean up"; an icon dropped anywhere stayed off the grid, and only Command pinned it (#4877). Quick Preview did not match `docs/design/tracker/preview-light-glass.png`: the bar was another colour than the window edge, ‹ › were tiny, a big grey area sat around the picture, and the window opened in the middle of the screen.
- **What changed:**
  - **Align to grid** (on by default) and **Arrange automatically** (off): two `TrackerSettings` values (`AlignToGrid`, `AutoArrange`), one setting for the Desktop and every folder window. They are in the Desktop's menu next to "Clean up", in "Arrange by" in folder windows, in Tracker's preferences (Windows) and on the Settings page Desktop and Deskbar (new Icons box). Tracker is the one place that changes them: the message `'R5gs'` (`kGridSettings` in `TrackerDefaults.h`) sets them, saves Tracker's settings and sends the notices `kAlignToGridChanged` and `kAutoArrangeChanged` to every pose view; an empty message only asks.
  - **A drop** (moving icons in a window, dropping them into another window, duplicating) goes to the nearest free grid spot (`_FreeGridLocation()`: rings of grid spots around the drop point, the nearest free one; the moved icons do not block each other). On the Desktop a spot under the Deskbar, under a replicant or off the screen is not free (`IsValidLocation()`). Command now drops an icon freely, the reverse of Haiku's Command-drop.
  - **Turning Align to grid on** puts every icon that is off the grid or on another icon on the nearest free spot (`_AlignToGridNow()`). Opening a folder does not, so an icon dropped freely with Command stays where it is.
  - **The grid follows the icon size**: it was already sized from the icon size, and BPose keeps locations scaled to 32 pixels; after a size change with Align to grid on, the icons go back onto the grid of the new size.
  - **Arrange automatically** puts the icons in the "Arrange by" order when it is turned on, when the folder is read, after files come or go, after a drop and after a size change, once per batch (`_ArrangeSoon()`), without clearing the selection or scrolling (`_ArrangeNow()`).
  - **Quick Preview:** a light frame around the fitted picture; the window edge, the bar and the area around the picture are glass with the GPU and the theme panel without (`set_window_glass()`, `set_view_glass()`, `docs/design/TRACKER-2027.md`); ‹ › are ordinary buttons with a chevron, square and as tall as Open with, with the same room on every side of the bar's buttons (owner, 6 Dec 2026); the window opens next to the Tracker window it came from (Tracker sends its frame as `r5:window_frame`). From the #4921 review: the application reaches its window through a `BMessenger` and quits only when no newer window opened (Space right after a close no longer locks a deleted window), and Tracker keeps only "installed" ("not installed" is asked again, at most every two seconds). The preview button is not shown on folders, disks or links to folders (owner, 6 Dec 2026); Space still previews them.
- **Mistake found in my own review before the build:** aligning every icon whenever a folder is read would have put an icon dropped freely with Command back on the grid the next time the folder opened; that call is gone.
- **Owner's choices after run 2 (6 Dec 2026):** a press on the preview button of an icon now drags the icon when the mouse moves, as anywhere else on it (with the other selected icons); only a click without moving opens Quick Preview. A file without an application of its own (for example an empty file without a type) got "Open with Tracker" in Quick Preview, and Tracker cannot open it: that was the alert "Could not open f1 with application Tracker" in run 2. The button now says "Open with…" and opens Tracker's Open with window. Both tested in runs 10 and 11.
- **Status bar:** the selection size that R5 shows after the count ("1/5 selected · 43.65 KiB") stayed on the old size when another item was selected and the count did not change, because the count view only redrew on a new count. It now also redraws when the size changes (`fLastSelectionSize` in `CountView.h`, now in `distro/`); a folder size that finishes counting updates it too. Found in the run 10 screenshots; run 11 shows "1/5 selected · 0 bytes" for the empty file.
- **FAT (runs 14 to 18, after #4946 made a USB stick belong to the person signed in):** every temporary name Tracker uses (during Replace, a link that replaces a file, an undo on another disk and a rename) began with a dot and had no other dot, and R5's FAT driver refuses such a name, so these steps failed on FAT (syslog: "file name '.r5-rename-…' is not permitted"). They now end in `.tmp` and stay hidden. A case-only rename ("Trip 1.jpg" to "trip 1.jpg") still failed: syslog "could not rename \".r5-rename-752-0.tmp\" to \"trip 1.jpg\": File or Directory already exists". The FAT driver puts every name it is asked for into the kernel's entry cache in the case it was asked, and a rename removes only the old name, so "trip 1.jpg" still found the file after the first step. Tracker now renames a case-only change in place, once it has seen that the new name finds the same file (FAT changes the case in place); the temporary name is only the fallback. That rename counts only when the folder itself shows the new name and no longer the old one: a rename onto a second hard link of the same file can succeed without changing anything (review of #4934); then the temporary-name route runs and reports "already exists". A rename that fails writes the reason to the syslog.
- **Mistakes found by the QEMU runs:** run 1: aligning did not redraw the window (now `Invalidate()` after `_AlignToGridNow()`); Quick Preview showed a text file blank (it now falls back to the plain bytes when the styled text comes out empty, with a syslog line). The guest script had wrong grab points, a wrong device pattern and no `sync`. Run 2: the guest script mounted its test disks under `/`, used Ctrl+A where Tracker selects all with Alt+A, grabbed icons on their clear corner, and pressed Space without an active Tracker window. Runs 3 to 11, all in the test tools, not in Tracker: only root may mount, so a root launch job (`scripts/tracker-grid-root.sh`, `TRTEST_ROOT`) now makes the test disks; the harness drag held still for half a second at the start, which Tracker takes as a long press (its menu opened and Open ran on up to 2000 files), so it now moves at once; `hey -s` printed no answer; an extra Enter in B2 opened StyledEdit; F3 now uses a query window, because Haiku no longer shows other volumes' Desktop folders on the Desktop; the occupied-spot drop landed on the folder and moved the file into it; under a host load of 10 to 18, G3 and A4 needed a wait and a second try or Escape; the harness read a half-written serial line; F3 looked for the second disk's Trash in `home/Desktop/Trash`, where R5 keeps it: the path now comes from `finddir -v`. Runs 14 to 16: the test FAT disk was mounted by root, so it stayed root's; the root script now mounts it after Sign in for the person signed in, with the `uid`/`gid` parameters the mount_server uses for a stick. The script's write probe was named `.w`, which FAT refuses; O1 asked Tracker before it answered.
- **Tested:** AMD64 builds with `scripts/build-locked.sh`, QEMU runs on a copy of the image with `scripts/tracker-grid-guest.sh` (`generated/tracker-grid-run-1/` to `-19/`). Runs 10 to 13 (11 to 13 with the status bar fix; run 13 passes every step but O1 and O4): drops snap to the grid and an occupied spot gives the next free one; Align to grid, Arrange automatically and the icon size from the menus; the Settings window opens at 1030 by 610; Quick Preview of a picture ("Open with ShowImage"), next, close and reopen, a text file, the window is active and quits; the preview button opens "Open with…" for an untyped file, and dragging from it moves the icon without a preview; D1, A2, A3, B2, A4, A8, A6, D2, A1, F1, F2, F3 (the file from the second disk goes to that disk's Trash, `home/trash` there, and Undo brings both back) and the drop of 500 files (G3) give the wanted result, Tracker stays up. Aligning, run 11: 6.0 ms for 60 Desktop icons, 7.6 ms for 2000 icons on the grid, 362.9 ms for 2000 icons all off the grid; these times change a lot with the host load (2000 off the grid: from 172 ms to 5.9 s over the runs). Tracker names a kept copy "x.txt copy", as Haiku does. Run 18 (build with all fixes, FAT disk of the signed-in account uid 1001): O1, a link that replaces a file on FAT, keeps the file and leaves nothing behind; O4 renames "Trip 1.jpg" and "Trip 2.jpg" to "trip 1.jpg" and "trip 2.jpg" with no rename error in the syslog. Run 19, the whole guest script on the build with every fix: every step gives the wanted result, O1 and O4 on FAT included, with no rename error in the syslog. H1 (a file renamed onto its own hard link) cannot happen on BFS: `ln` is refused there ("Operation not allowed"), so Tracker renamed "a" to "b" as an ordinary rename.
- **Limits:** on FAT, a name whose only dot is the first character (".DS_Store", ".Trashes") cannot be made (#4949), and after a rename or delete a name in other capitals can still find the file (#4950); both are in the FAT driver and get their own fix. Tracker's in-place case rename does not depend on #4950.
- **Not tested:** a real USB stick; the hard-link check on a file system that has hard links. Two screens, a Command-drop (the harness cannot hold a key during a drag), the timing races S2, Q2 and Q5; ARM64 and RISC-V are not built.
- **Limits:** with Arrange automatically on, a dragged icon goes back into its place in the order (no reordering by drag, as Windows does). Resizing a folder window does not rearrange it. The Deskbar's area is Tracker's own `IsValidLocation()`; the shared work-area function for window snapping in the issue is not part of this.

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
