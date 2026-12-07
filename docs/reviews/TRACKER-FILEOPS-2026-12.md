# Review of Tracker's file operations (December 2026)

Scope: the three pull requests that changed Tracker's file operations, and the code
around each change, also outside the changed lines.

| PR | Title | Merged |
|----|-------|--------|
| [#4648](https://github.com/r5-operating-system/r5os/pull/4648) | Tracker - moving files never deletes the original after a failed copy | 25 Nov 2026 |
| [#4893](https://github.com/r5-operating-system/r5os/pull/4893) | Tracker - read many directory names in one call | 4 Dec 2026 |
| [#4915](https://github.com/r5-operating-system/r5os/pull/4915) | Tracker - folder sizes, rename many files at once, one question when a file is already there | 4 Dec 2026 |

Method: the PR diffs were read with `gh pr diff`. The R5 sources were read on `main`
at `394604ff865` in `distro/desktop/src/kits/tracker/`. Haiku's originals were read with
`git show HEAD:haiku/src/kits/tracker/<file>`. Nothing was built, booted or run. Quick
Preview (#4921) and the icon grid are out of scope.

Every line number below is in `distro/desktop/src/kits/tracker/` on `394604ff865`.

**Confirmed** means the whole path from the trigger to the result was followed in the
code. **Plausible** means part of the path depends on behavior outside this tree (a
file system, the kernel, timing), and the entry says what would confirm it.
**Pre-existing** means Haiku's original code has the same bug. Some of those bugs are
new to the user because an R5 change now reaches them more often or without asking.

Severity: **data loss**, **crash**, **wrong result**, **minor**.

## PR #4915: conflict question, rename many, folder sizes, copy queue

| id | severity | file:line | trigger | what happens | proposed fix | status |
|----|----------|-----------|---------|--------------|--------------|--------|
| A1 | data loss | `FSUtils.cpp:2655-2657` (silent merge), `FSUndoRedo.cpp:324` (undo) | Copy folder `F` into `D` when `D/F` already exists, then Edit > Undo. | Folders are merged without a question since #4915. The copy's undo item lists `D/F` as created. Undo calls `FSDeleteRefList(..., confirm=false)`, which permanently deletes `D/F` with everything that was in it before the copy, not just the merged files. Haiku asked before a merge ("may contain items with the same names"), so this now happens without any warning. | Record only the entries this copy created (see D1). For a merged folder, record the files created inside it instead of the folder. | confirmed; the undo bug is pre-existing (D1), #4915 removed the warning |
| A2 | data loss | `FSUtils.cpp:2457` (count), `FSUtils.cpp:2659-2681`, `ConflictAlert.cpp:228` (checkbox on), `ConflictAlert.cpp:265` (Replace default), `FSUtils.cpp:2513-2534` | Copy or move a selection that has one clashing file and one or more clashing folders, and press Enter on the first question. | `PreFlightNameCheck` counts every name clash, folders included, but folders never ask. The first file question says "Do the same for the other N files", with N counting the folders. The checkbox is on and Replace is the default button, so Enter sets `kReplaceAll`. `AskInMergedFolder` then replaces every clashing file inside the merged folders without asking. Those files were never counted, shown or named. The same happens after the first question inside a merged folder: label "the other files", checkbox on, Enter replaces the rest of the job. | Count only file-against-file clashes. Start the checkbox off. Do not carry a top-level "all" answer into merged folders unless the label says so. Make Enter something other than "Replace all" (Keep both or Skip). | confirmed |
| A3 | data loss | `FSUtils.cpp:2163-2164`, `FSUtils.cpp:1995-2029`, `FSUtils.cpp:2398-2406` | Move a folder named `Photos` to Trash while Trash already holds a folder named `Photos`. | `MoveEntryToTrash` picks the free name `Photos copy` and passes it as `newName`. `MoveItem` ignores `newName` for a folder on the same disk and calls `RecursiveMove`, which merges into the existing `Trash/Photos`. Since #4915, a clashing file inside asks "already in Trash" with Replace as default. Replace calls `MoveTo(..., clobber=true)`, which permanently overwrites the earlier trashed file. Haiku did the same overwrite without asking. The merged files keep no restore path: the attribute was written on the source folder, which is then removed. | Pass `newName` to `RecursiveMove` and use `MoveTo(destDir, newName)` for the top level. A Trash move must never merge. | confirmed in code, pre-existing (Haiku overwrote without asking); a QEMU run would show it |
| A4 | wrong result | `PoseView.cpp:1300-1303` (`WindowActivated` commits), `TextWidget.cpp:658-662`, `RenameMany.cpp:165-199` | Select several files, press F2, then click another window or anywhere outside the field without typing. | Leaving the field commits the edit (`CommitActivePose(true)`). Rename many does not compare the field with what it started with, so all files are renamed to "first name 1", "first name 2" and so on. A single rename with unchanged text changes nothing. | Rename only on Enter. Treat leaving the field and an untouched field as "no change". | confirmed |
| A5 | wrong result | `RenameMany.cpp:97-101` against `FSUtils.cpp:811-850` and `FSUtils.cpp:859-905` | Ctrl+A in `/boot/home`, F2, type a name, Enter. Or the same in a folder under `/boot/system` or on a read-only disk. | The single rename goes through `EditModelName` and `ShouldEditRefName`. Those refuse the Desktop, localized-name folders, virtual folders and read-only disks, and ask before renaming a well-known folder (`ConfirmChangeIfWellKnownDirectory`). Rename many skips only volumes, the root and the Trash, so it renames `config`, `Desktop` and system folders without the question. Moving `config` breaks the person's settings for the next sign-in. | Run each file through the same checks as the single rename, ask once for well-known folders, and leave out what the single rename refuses. | confirmed |
| A6 | wrong result | `RenameMany.cpp:193-195`, `TextWidget.cpp:660` | A long name (the field allows 255 bytes, then " 12" and the extension are added), a name with `:` on FAT, a file that is locked, or a name taken by another program after the `Contains()` check. | `Rename()` fails, the file is skipped, and nothing is shown. The result of `rename_many_commit()` is ignored. `undo.Add()` runs before the rename, so the undo step contains renames that never happened. Undo then tries to rename whatever now has the new name. | Check the final length before renaming. Add to the undo step only after a successful rename. Show one alert that lists the files that were not renamed. | confirmed |
| A7 | wrong result | `RenameMany.cpp:185` | Rename many on a FAT or exFAT stick, where the new name differs from the old one only in case ("Trip 1.jpg" to "trip 1.jpg"). | `BDirectory::Contains()` finds the file itself (case-insensitive lookup), so the number is counted as taken and skipped. The result no longer matches the hint. | Treat a match on the file's own node (compare `node_ref`) as free. | plausible: confirm the FAT lookup is case-insensitive with a stick |
| A8 | minor | `RenameMany.cpp:147-160` against `RenameMany.cpp:180-189` | Some numbers are taken, or a selected file already has one of the new names. | The hint shows "… 1 … N", but taken numbers are skipped, so the last name differs and a file can get a higher number than the hint promised. | Compute the real names once, show them in the hint, and use the same list to commit. | confirmed |
| A9 | crash | `RenameMany.cpp:37-39` | Window A commits a rename many (for example on deactivation, A4) while window B starts one with F2. | `sView`, `sRefs` and `sIsFolder` are process-global and have no lock. Every Tracker window has its own thread. B's `rename_many_begin` clears and refills `sRefs` while A's commit loop reads it, so A's text can be applied to B's selection, or the vector is read while it changes. | Keep the state per `BPoseView`, not in statics. | plausible: needs the two threads to overlap; the commit of many files takes long enough |
| A10 | wrong result | `TextWidget.cpp` (`DisallowFilenameKeys` only filters typed keys), `RenameMany.cpp:194` | Paste text that contains `/` into the rename-many field, while a subfolder with the part before the `/` exists. | `BEntry::Rename("sub/name 1.jpg")` treats the name as a path relative to the folder and moves every selected file into `sub`. A single rename has the same path. | Refuse names with `/` before renaming, in both paths. | plausible, pre-existing for single rename: confirm whether `BTextView` paste drops disallowed characters |
| A11 | wrong result | `FSUtils.cpp:2894-2922` (`FSRecursiveCalcSize`), used by `FolderSizes.cpp:118` and `InfoWindow` | List view of `/boot/home` (the `users` folder holds 0700 homes), or `/boot/home/Shared` with another person's private folder. | `BDirectory subdir(&entry)` fails with permission denied, its `InitCheck()` is not checked, `GetNextEntry` fails at once and the call returns `B_OK`. The folder shows a partial sum as its size, which #4627 meant to prevent. | Check `subdir.InitCheck()`. Show "–" (or a "more than" size) when something could not be read. | confirmed; the function is pre-existing, #4915 shows its result for every folder |
| A12 | wrong result | `FSUtils.cpp:2912-2918` | Folder size of a folder that contains a mount point, for example `home` in a `/boot` window, if the home packagefs is mounted at `~/config`. | The walk does not compare `st_dev`, so it enters the mounted volume and counts it. With packagefs it counts the package contents and the `packages` folder with the package files, so the same data is counted twice. | Skip entries whose `st_dev` differs from the top folder's, as `CopyFolder` does at `FSUtils.cpp:1949`. | plausible: confirm the mount point with `df` in R5 |
| A13 | wrong result | `FSUtils.cpp:2908-2910` | A file is removed while its folder is counted (a download folder, logs, a cache). | `GetStat` fails with `B_ENTRY_NOT_FOUND` and the whole count fails, so the folder shows "–". | Skip entries that are gone. | confirmed |
| A14 | minor | `FolderSizes.cpp:114-119` | Open a large USB stick in list view and unmount it at once. | The count thread keeps directories on the stick open, so unmounting reports the volume as busy until the count ends. | Cancel and forget counts on a device when it is unmounted (`kUnmountVolume`, `B_DEVICE_UNMOUNTED`). | plausible: confirm with a stick |
| A15 | wrong result | `FolderSizes.cpp:172-185`, `PoseView.cpp` `AttributeChanged` (`FolderSizes::Forget`) | A file changes two levels down, or a folder is renamed or moved before its count runs. | Only a stat change of the folder itself forgets its size, so the parent and every folder above it keep an old size. A queued job keeps the old `entry_ref`, so a renamed folder fails ("–") until its window opens again. | Forget the sizes above a changed folder. Find the folder again from its `node_ref` when its job starts. | confirmed |
| A16 | minor | `Tracker.cpp:749-777` | A folder count ends while a Tracker window shows a modal alert (a rename clash, a name too long). | The app thread takes each window's lock with no timeout (`AutoLock<BWindow>`). A window in `BAlert::Go()` keeps its lock, so the app thread waits until the alert is closed. The thumbnail handler does the same, but folder counts end far more often. | Post the notice to every window without locking it, and let the window check whether it shows that folder. | plausible: pattern pre-existing (`kUpdateThumbnail`) |
| A17 | crash | `FolderSizes.cpp:137-140`, `FolderSizes.cpp:187-191` | Quit Tracker while a count runs. | The count thread is not stopped or waited for. It checks `be_app != NULL` and then posts to it, which races with `~BApplication`. | Set the cancel flag and wait for the thread in `TTracker::Quit`, or post through a `BMessenger`. | plausible: timing |
| A18 | minor | `FSUtils.cpp:2914`, `CountView.cpp` `selection_size()` | List view shows sizes, the count line adds a selection. | A folder size is allocated blocks (`st_blocks * 512`), a file size is bytes (`st_size`), and the count line adds both. A folder with one 10-byte file shows 4 KiB, and the selection total mixes the two. | Choose one meaning and use it for both; say which in the column header or tooltip. | confirmed |
| A19 | minor | `FolderSizes.cpp:76-78`, `FolderSizes.cpp:160` | Any redraw of a folder row. | Network shares are found by a hardcoded list of file system names. `fs_stat_dev()` runs on every `Get()`, which is called while drawing. | Decide per device once and keep it with the cache. Keep the list of network file systems in one documented table. | confirmed |
| A20 | wrong result | `FSUtils.cpp:1140-1142` (`InitCopy`), `FSUtils.cpp:1165` (`ticket.Enter`) | Start two copies to the same stick, each of which fits alone. | The free-space check, the name clash count and the total size run before the job waits in the queue. The second copy passed its check against the free space from before the first copy, and runs until the disk is full. The clash count can also be wrong by the time it runs. | Wait in the queue first, then run the checks. | confirmed |
| A21 | minor | `FSUtils.cpp:3405` (`_DeleteTask`), `FSUtils.cpp:3362-3370` | Delete files while a copy of them is waiting or running. Or empty the Trash while any copy runs. | Delete does not use the queue, so it can remove files a queued copy will read. Empty Trash takes every writable disk, so it waits for a copy on any disk. | Put delete in the queue. Let Empty Trash take only the disks whose Trash has items. | confirmed |
| A22 | minor | `ConflictAlert.cpp:296-303`, `StatusWindow.cpp` `AttemptToQuit` | Quit Tracker, log out or shut down while the conflict question is open. | A copy thread waits in `acquire_sem` without a timeout. `AttemptToQuit` cannot cancel it, so Tracker asks again every 0.1 s until someone answers. The #4648 changelog lists this limit for alerts. | Wait with a timeout and check `CheckCanceledOrPaused()`. Answer Stop when the job is canceled. | confirmed |
| A23 | minor | `FSUtils.cpp:2668-2706`, `FSUtils.cpp:2016-2023` | The file in the destination changes while the question is open, or another program creates the "Keep both" name right after it was chosen. | Replace removes whatever has the name when the answer comes, not the file that was shown. Keep both in `RecursiveMove` moves with `clobber=true` onto a name that was free a moment ago. | Compare the `node_ref` from the question before removing. Use `clobber=false` for Keep both and pick a new name on `B_FILE_EXISTS`. | confirmed in code, needs a race |

## PR #4648: a move keeps the original unless the copy fully succeeded

| id | severity | file:line | trigger | what happens | proposed fix | status |
|----|----------|-----------|---------|--------------|--------------|--------|
| B1 | data loss | `FSUtils.cpp:1963-1967`, `FSUtils.cpp:1980-1983` | Move a folder to another disk while a program writes a new file into one of its subfolders (a download, a log, a sync tool). | The inner `CopyFolder` copied everything it read and tries to remove the subfolder, which fails because the new file is there. The caller then calls `FSDeleteFolder(&entry)`, which deletes the subfolder with the new file. That file was never copied. #4648 kept this call. Since the inner call already removes the folder when the copy is complete, the outer delete only matters in exactly this case. | Remove the `FSDeleteFolder` call. If the inner remove fails, keep the folder and report it. | confirmed, pre-existing |
| B2 | data loss | `FSUtils.cpp:2702-2717` (`CheckName`), `FSUtils.cpp:1433-1437` (`CopyFileChecked`), `FSUtils.cpp:1386-1390` | Answer Replace, and then the copy fails: a read error, the free-space check, Stop, or Continue after an error. Or a move on the same disk fails, for example a standard account moving another person's file out of `/boot/home/Shared` (mode 1777, so `rename` fails with permission denied). | The destination file is removed before the copy or move starts. When the new file does not arrive, #4648's cleanup also removes the partial copy, so the old destination file is gone and nothing replaces it. On a copy the source is still there; on a move to the same disk the source is still there too. The file that was replaced is lost. | Copy to a temporary name in the destination and rename it over the old file (`clobber`) only after it is complete. For a move on the same disk, use `MoveTo(..., clobber=true)` without removing first. | confirmed, pre-existing |
| B3 | wrong result | `FSUtils.cpp:1711-1716`, `FSUtils.cpp:1790-1797` | Copy files with a large attribute (#4915 writes `Media:Thumbnail` on BFS) to a volume that has attributes but limits their size or names, for example ext2 or NTFS. | Every write error except read-only and unsupported now fails the whole file. The partial copy is removed, a move keeps the source, and each file asks "Continue?". Before, the data was copied and the attribute was lost. | Treat size and name limits (`B_FILE_TOO_LARGE`, `B_NAME_TOO_LONG`, `B_BAD_VALUE`) as "this attribute does not fit here": copy the data and report the lost attributes once per job. | plausible: confirm with a thumbnailed file on an NTFS or ext2 stick |
| B4 | minor | `FSUtils.cpp:1585`, `FSUtils.cpp:1662-1672` | Another program creates the destination name between `FindEntry()` and the open, and the copy then fails. | The destination is opened with `O_RDWR | O_CREAT` and without `O_EXCL` or `O_TRUNC`, so the other program's file is written over in place. The new cleanup then removes it. | Open with `B_FAIL_IF_EXISTS`. Remove only the node this copy created (compare its `node_ref`). | confirmed in code, needs a race; pre-existing open flags |
| B5 | wrong result | `FSUtils.cpp:2185-2188`, `FSUtils.cpp:1972-1973` | Move a file to another disk from a folder you can read but not write (a read-only share, another person's folder). | The copy succeeds, `Remove()` fails, and its result is ignored. The move reports success and the file now exists in both places. | Check the result of `Remove()` and report "copied, but the original could not be removed". | confirmed, pre-existing |
| B6 | minor | `Tracker.cpp:379-450`, `Tracker.cpp:467-472` | Quit while a copy still runs. | `QuitRequested` runs again every 0.1 s. Each round disables state saving on every window (`SetSaveStateEnabled(false)`, line 415) and rewrites the open-windows attribute. If the quit never completes (the shutdown is canceled), those windows stop saving their position and size. | Save the window list and disable saving only once `AttemptToQuit()` returns true. | confirmed |

## PR #4893: read many directory names in one call

The change itself is correct. `CachedEntryIterator::GetNextDirents` asks for as many
records as still fit and walks each one by `d_reclen`. The kernel only returns records
that fit in the buffer, and when the next record does not fit it returns
`B_BUFFER_OVERFLOW` without moving the directory position. The check at
`EntryIterator.cpp:299-304` keeps room for the longest name before asking again. Nested
use (the Desktop's `CachedEntryIteratorList` over `CachedDirectoryEntryList`) is fine
because the inner list returns at most one record per call.

| id | severity | file:line | trigger | what happens | proposed fix | status |
|----|----------|-----------|---------|--------------|--------------|--------|
| C1 | minor | `EntryIterator.cpp:283-297` | A file system returns a record with `d_reclen` 0 or larger than the rest of the buffer. | The loop stops, but the kernel has already moved the directory position past all records of that call, so the rest of them never show. Nothing is reported. | Set `fStatus = B_BAD_DATA` and log the file system name. | confirmed in code; needs a broken file system |
| C2 | minor | `EntryIterator.cpp:276-277` | A read error in the middle of a folder (a failing stick, a share that drops). | A negative result ends the fill like the end of the folder, and `fStatus` is not set, so the window shows part of the folder without any message. | Keep the error in `fStatus` and let `AddPosesTask` show it. | confirmed, pre-existing |
| C3 | minor | kernel `read_dir` hooks | Folders on file systems other than BFS. | Haiku's Tracker always asked for one record, so the multi-record paths of the other `read_dir` hooks were rarely used by Tracker. No bug was found in the code read for this review. | List a folder with more than 100 entries on FAT, exFAT, NTFS, ISO 9660, UDF, ext2, packagefs, ramfs and an NFS or SMB share, and compare the count with `ls \| wc -l`. | plausible: test, not a finding in code |

## Surrounding paths

| id | severity | file:line | trigger | what happens | proposed fix | status |
|----|----------|-----------|---------|--------------|--------------|--------|
| D1 | data loss | `FSUndoRedo.cpp:298-328`, `FSUtils.cpp:1130-1132`, `FSUtils.cpp:1301` | Copy `a.txt` into a folder that already has `a.txt`, answer Skip or Stop, then Edit > Undo. The same follows a copy stopped while it waits in the queue (#4915), and a copy that failed its checks (no free space). | The undo item is recorded whatever happened. Undo of a copy calls `FSDeleteRefList(target names, async, confirm=false)`, which permanently deletes every destination entry with a name from the original list. The person's own `a.txt`, which this copy never touched, is deleted without a question and without the Trash. | Remove a target from the undo list when it is skipped, stopped or merged, and drop the undo item when nothing was copied. Undo a copy by moving the copies to the Trash. | confirmed, pre-existing |
| D2 | data loss | `FSUndoRedo.cpp:383-395` | Move files with Skip on some clashes (or a folder merge), then Edit > Undo. | Undo moves the destination entries of every listed name back to the source folder, including the skipped ones that were already there. A skipped original still sits in the source folder, so the undo shows the conflict question with Replace as default, and Enter replaces the original. | Record only what was moved, as in D1. | plausible: follows the same list logic as D1; confirm with a run |
| D3 | minor | `FSUtils.cpp:2639-2650` | Copy or move a folder onto a file with the same name, or a file onto a folder. | The guard is written `!(moveMode == kCreateLink \|\| moveMode != kCreateRelativeLink)`, which is false for every copy and move, so it never fires. A folder can replace a file after the conflict question (which shows the folder as a file). A file against a folder gets Replace, which then fails with an error. | Write `moveMode == kCreateRelativeLink` as Haiku meant it. | confirmed, pre-existing typo |
| D4 | minor | `FSUtils.cpp:2004-2029` | Move a folder on the same disk into a folder that holds a file with the same name. | `subDir` does not open, and the children fail with an error. If the source folder is empty, `entry->Remove()` removes it anyway, and the move reports success. Every `Remove()` result in `RecursiveMove` is ignored. | Check `subDir.InitCheck()` and the `Remove()` results. | confirmed, pre-existing |

## R5 rules

- SPDX snippets: every R5 change in the copied Haiku files is inside a snippet, and the
  new files (`ConflictAlert`, `DiskQueue`, `FolderSizes`, `RenameMany`) have MIT file
  headers. Old lines say "R5OS Contributors" and new ones "R5 Operating System
  Contributors", which `AGENTS.md` allows.
- No string patches: all changes are in `distro/` copies.
- Translation: every user text in the changed code is in `B_TRANSLATE` (conflict
  question, waiting line, rename hint, "Recalculate folder size", "Error calculating
  folder size.").
- Hardcoding: the network file system list in `FolderSizes.cpp:76` (A19), and
  `DiskQueue.cpp` repeats the value of `kUserCanceled` from `FSUtils.cpp` as its own
  constant, which breaks silently if that enum changes.

## Count

| severity | #4915 | #4648 | #4893 | surrounding | total |
|----------|-------|-------|-------|-------------|-------|
| data loss | 3 (A1, A2, A3) | 2 (B1, B2) | 0 | 2 (D1, D2) | 7 |
| crash | 2 (A9, A17) | 0 | 0 | 0 | 2 |
| wrong result | 10 (A4, A5, A6, A7, A10, A11, A12, A13, A15, A20) | 2 (B3, B5) | 0 | 0 | 12 |
| minor | 8 (A8, A14, A16, A18, A19, A21, A22, A23) | 2 (B4, B6) | 3 (C1, C2, C3) | 2 (D3, D4) | 15 |

Pre-existing in Haiku: A3, A10 (single rename), A16 (pattern), B1, B2, B4 (open flags),
B5, C2, D1, D2, D3, D4, and the function behind A11, A12 and A13.

## Samenvatting voor de eigenaar

Ik heb 36 punten gevonden: 7 waarbij bestanden verloren kunnen gaan, 2 mogelijke
crashes, 12 verkeerde resultaten en 15 kleine punten. Veel van de ergste zaten al in
Haiku, maar de nieuwe vraag ("bestand bestaat al"), het samenvoegen van mappen zonder
vraag en de wachtrij maken ze makkelijker te raken.

De vijf die het meest uitmaken:

1. **Ongedaan maken na kopiëren wist je eigen bestanden (D1, A1).** Kopieer je iets
   naar een map waar al een bestand met die naam staat en kies je Overslaan of Stop,
   dan wist Ongedaan maken dat bestaande bestand, definitief en zonder vraag. Bij een
   map die is samengevoegd wist het de hele bestaande map.
2. **"Doe hetzelfde voor de andere bestanden" staat standaard aan en telt verkeerd
   (A2).** Met één keer Enter worden ook bestanden binnen samengevoegde mappen
   vervangen, zonder dat je ze te zien kreeg.
3. **Vervangen gooit het oude bestand weg vóórdat het nieuwe er veilig staat (B2).**
   Mislukt de kopie (leesfout, schijf vol, Stop) of mag je het bestand niet verplaatsen
   (Shared bij een gewoon account), dan ben je het oude bestand kwijt en heb je geen
   nieuw.
4. **Prullenbak voegt mappen met dezelfde naam samen (A3).** Gooi je twee keer een map
   "Foto's" weg, dan kan de tweede de bestanden uit de eerste overschrijven.
5. **Veel bestanden tegelijk hernoemen gaat te snel en te ver (A4, A5).** F2 en dan
   ergens anders klikken hernoemt alles. En het slaat de controle over die de gewone
   hernoeming doet, dus ook `config` en systeemmappen worden zonder vraag hernoemd.

Bij een verplaatsing naar een andere schijf is er ook een race (B1). Komt er tijdens
het verplaatsen een nieuw bestand in een submap, dan wordt dat gewist zonder dat het
gekopieerd is.

Het lezen van veel mapnamen tegelijk (#4893) is in orde. Wel moet het nog getest
worden op andere bestandssystemen dan BFS.

Niets hiervan is gebouwd of op een machine getest: dit is alleen code gelezen. De
punten die "plausible" heten, hebben nog een test nodig.
