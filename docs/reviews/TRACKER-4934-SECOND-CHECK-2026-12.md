<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Second check: #4935 fixes in PR #4934 (`r5/tracker-grid` @ `19217852fab`)

Checked commits `82639966b5a` and `19217852fab` on `r5/tracker-grid` against all 32 findings from PR #4935 (`docs/reviews/TRACKER-4934-2026-12.md`). Code read only; nothing built or booted.

**Totals:** 29 `fixed`, 1 `partly fixed` (`O4`), 2 `fixed but a new bug` (`Q3`, `Q5`), 0 `not fixed`. All 4 data-loss findings (`F1`, `F2`, `F3`, `O1`) are fixed. No new bugs were found in `FSUndoRedo.cpp`, `FSUtils.cpp`, `DiskQueue.cpp`, or `PoseView.cpp`.

## Status of all 32 findings from #4935

| id | status | file:line (`19217852fab`) | note |
|----|--------|---------------------------|------|
| F1 | fixed | `FSUtils.cpp:2776, 2799`, `FSUndoRedo.cpp:357, 653` | `MoveItem` calls `undo.SetTarget(ref, now)` after `MoveTo`/`RecursiveMove`, so Undo moves the Keep both / Trash target, not the pre-existing file. |
| F2 | fixed | `FSUtils.cpp:2270, 2372, 2817-2820` | `CopyFolder` sets `*_made` only after `CreateDirectory` succeeds or `kMerge` opens the folder; `MoveItem` sets `*created = made`. |
| F3 | fixed | `FSUtils.cpp:2776, 2799`, `FSUndoRedo.cpp:653` | `undo.SetTarget(ref, now)` stores each trashed item's actual `(trashDevice, trashDirIno, name)`, so multi-volume Trash undo restores from each disk's own Trash. |
| O1 | fixed | `FSUtils.cpp:2607-2630, 2710-2731` | Link replacement creates `.r5-link-<tid>-<time>` first and renames over `finalName` (checking `node_ref`) only after `CreateSymLink` succeeds; FAT/exFAT keeps the old file. |
| F4 | fixed | `FSUtils.cpp:777-791` | `MoveBackOne` checks `BEntry(&item.current).Exists()`; an incomplete cross-volume move-back stays in the staging folder (renamed to visible `" copy"`) and returns `B_ERROR`. |
| O5 | fixed | `FSUtils.cpp:3180-3189` | `AskInMergedFolder` gives a file colliding with a subfolder a free `" copy"` name via `FSMakeOriginalName`. |
| O4 | partly fixed | `RenameMany.cpp:263-295, 356`, `FSUndoRedo.cpp:737-763` | `rename_one` handles case-only rename on FAT/exFAT via a temporary name with rollback, **missing:** `UndoItemRename::Undo()` and `Redo()` (`FSUndoRedo.cpp:737-763`) still call `entry.Rename()` directly without the two-step temp rename, so Undo/Redo on FAT/exFAT can still fail with `B_FILE_EXISTS` (plausible, needs stick test). |
| S2 | fixed | `DeskbarModule.cpp:1393-1394` | `_ApplyGrid` sends `'R5gs'` to Tracker with a 1-second timeout (`1000000`). |
| Q2 | fixed | `PreviewWindow.cpp:90-91, 542-559, 625-638, 781-782`, `QuickPreviewApp.cpp:163` | `sLoadThreads` (under `sLoadLock`) tracks every load thread and `main()` calls `PreviewWindow::WaitForLoads()` before exit. |
| Q3 | fixed but a new bug | `PreviewWindow.cpp:700-730, 779, 808-821` | Text read/translation moved into `_LoadThread`, **but** introduces `N1` (>256 KiB text exceeds Haiku's `PORT_MAX_MESSAGE_SIZE` and leaves `fLoading = true` forever) and `N2` (0-byte text files show as generic icon). |
| Q5 | fixed but a new bug | `PreviewWindow.cpp:484-499, 508-537`, `QuickPreviewApp.cpp:44-76` | Late `B_REFS_RECEIVED` messages are forwarded back to `be_app` while `fClosing` is true, **but** introduces `N3` (1-second AB-BA lock stall when `be_app->QuitRequested()` races with `PreviewWindow::QuitRequested()`). |
| F5 | fixed | `FSUtils.cpp:1240-1242, 1394-1429` | `ticket->Enter()` runs inside `InitCopy` before `CalcItemsAndSize` and the free-space check, and `kDuplicateSelection` no longer inserts uninitialized `destRef.device == -1`. |
| F6 | fixed | `PoseView.cpp:6582`, `FolderSizes.cpp:288, 306` | `BPoseView::FSNotification` calls `FolderSizes::ForgetDevice(device, false)` on `B_DEVICE_UNMOUNTED`. |
| O6 | fixed | `ConflictAlert.cpp:308`, `StatusWindow.cpp:485-497`, `RenameMany.cpp:245-249` | `BStatusWindow::CheckCanceled()` checks cancellation without suspending on pause; `RenameMany` adds `=0` and `one` plural forms. |
| G1 | fixed | `PoseView.cpp:4766-4802` | `_AlignToGridNow()` collects `!pose->HasLocation()` poses into `unplaced`, places them, and adds them to `fVSPoseList` and `cells`. |
| G6 | fixed | `PoseView.cpp:1072-1073` | `BPoseView::DetachedFromWindow()` stops watching `kAlignToGridChanged` and `kAutoArrangeChanged`. |
| F7 | fixed | `EntryIterator.cpp:569-578` | `EntryIteratorList::GetNextDirents` checks child `EntryListBase::InitCheck()` when `result == 0` and preserves errors `< B_OK`. |
| F8 | fixed | `FSUtils.cpp:4136-4137` | `empty_trash` skips volumes whose `Device()` is not in `devices`. |
| F9 | fixed | `FSUtils.cpp:3628-3629, 3702-3709` | `FSRecursiveCalcSize` sums `st_size` for regular files (matching `FolderSizes`), and `CalcItemsAndSize` adds `blockSize` per entry for its copy estimate. |
| O2 | fixed | `RenameMany.cpp:100` | Clamps `#` padding width to `std::min(end - start, (int32)16)` so `number` fits in `digits[32]`. |
| O3 | fixed | `RenameMany.cpp:317` | Removed `state.base == pattern` check; Enter on the unchanged base name numbers the files. |
| G2 | fixed | `PoseView.cpp:4668-4669, 4691-4692, 4709-4742` | Ring search stays within window `right`; fallback scans row by row inside window width / Desktop bounds and keeps a valid Desktop spot. |
| G3 | fixed | `PoseView.h:101-115`, `PoseView.cpp:4563-4650, 4777-4802, 6005-6033, 7138-7168` | `GridCells` hashes icon rects per `(row, col)` cell, built once per align, drag, or drop. |
| G4 | fixed | `PoseView.cpp:6123-6124` | Passes `pinToGrid = false` when `destWindow == NULL`. |
| G5 | fixed | `PoseView.cpp:4549-4555, 5254` | `TrySettingPoseLocation` calls `_FreeGridLocation(NULL, point)` and `_PoseRectAt` handles `pose == NULL`. |
| S1 | fixed | `DeskbarModule.cpp:1371-1406` | `_ApplyGrid` and `_ApplyChoices` run independently so neither blocks nor rolls back the other. |
| S3 | fixed | `DeskbarModule.cpp:495` | Added `icons grid arrange` to `DeskbarModule::Keywords()`. |
| Q1 | fixed | `QuickPreviewApp.cpp:95-146` | Finds the `BScreen` containing `tracker`'s center and tries the left side of `tracker` before clamping. |
| Q4 | fixed | `PreviewWindow.cpp:225` | Switches to `B_ALPHA_OVERLAY` before drawing the picture over the opaque light frame. |
| Q6 | fixed | `PreviewWindow.cpp:207-208` | Guards `if (room.Width() < 1 || room.Height() < 1) return;`. |
| R1 | fixed | `CHANGELOG.md:9-112` | Lists every `#4931` and `#4935` finding ID and states nothing was built or booted. |
| R2 | fixed | `Tracker.cpp:823, 860` | New `kGridSettings` snippet uses `R5 Operating System Contributors`. |

## New findings introduced by the #4935 fixes

| id | severity | file:line (`19217852fab`) | trigger | what happens | proposed fix | confirmed or plausible |
|----|----------|---------------------------|---------|--------------|--------------|------------------------|
| N1 | crash or hang | `distro/apps/quickpreview/PreviewWindow.cpp:711, 724, 779` (`haiku/src/system/kernel/port.cpp:446, 1561`) | Preview any text file or styled document whose `"plain"` or `"styled"` payload exceeds ~255 KiB (up to `kMaxPlainText` = 4 MiB). | `_LoadThread` copies up to 4 MiB into `BMessage result` via `result.AddData(...)` and sends it over a kernel port (`job->target.SendMessage(&result)`). Haiku rejects port messages larger than `PORT_MAX_MESSAGE_SIZE` (`256 * 1024`) with `B_BAD_VALUE`. `_Loaded` never runs, so `fLoading` stays `true` forever and Quick Preview is permanently stuck (arrow keys and new Space presses never start another load until the window is closed). | Pass a heap-allocated `BMallocIO*` / `BString*` via `result.AddPointer(...)` (same pattern as `BBitmap*`), deleting it if `SendMessage` fails. | confirmed |
| N2 | wrong result | `distro/apps/quickpreview/PreviewWindow.cpp:707-730` | Preview an empty plain-text file (`0` bytes, `text/plain`). | `styled.BufferLength() > 0` and `st.st_size > 0` are both false, so `done` stays `false` and `kind` falls back to `kOther`, showing a generic icon instead of an empty text view. | When `plainType && st.st_size == 0`, set `done = true` (empty text) and let `_Loaded` show the empty `fText` view. | confirmed |
| N3 | crash or hang | `distro/apps/quickpreview/PreviewWindow.cpp:535` | Press Esc/Space in Quick Preview at the same time `be_app->QuitRequested()` runs (Cmd+Q or logout). | `PreviewWindow::QuitRequested()` holds the window lock and calls synchronous `be_app_messenger.SendMessage(&closed, &reply, 1000000, 1000000)` while `BApplication::QuitRequested()` on the app thread tries to `Lock()` `PreviewWindow`, causing a 1-second AB-BA lock-order stall until the timeout expires. | Post `kMsgPreviewWindowClosed` asynchronously (or unlock/handle closing without a synchronous round-trip from `QuitRequested()`). | plausible (requires simultaneous window close and app quit) |
