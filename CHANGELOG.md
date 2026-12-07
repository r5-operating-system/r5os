# R5OS changelog (lokaal)

<!-- changelog-archive: begin -->
Older entries are in `docs/changelog/`, one file per ISO week (Monday to Sunday), moved word for word by `scripts/changelog-archive.py`. Search there too (`grep -r <term> CHANGELOG.md docs/changelog/`).

- [2026-W49](docs/changelog/2026-W49.md): 2026-11-30 to 2026-12-06, 95 entries
- [2026-W48](docs/changelog/2026-W48.md): 2026-11-23 to 2026-11-29, 105 entries
- [2026-W47](docs/changelog/2026-W47.md): 2026-11-16 to 2026-11-22, 239 entries
- [2026-W46](docs/changelog/2026-W46.md): 2026-11-09 to 2026-11-15, 183 entries
- [2026-W44](docs/changelog/2026-W44.md): 2026-10-26 to 2026-11-01, 2 entries
<!-- changelog-archive: end -->

## 2026-12-07 - Tracker: crashes, races and speed from Gemini's review

- **Problem:** Gemini read Tracker and its helpers and listed 32 rows (`generated/TRACKER-REVIEW-GEMINI.md`). Each row was checked in the code on main first, not taken on trust; the table with what is true, what is not and what was done is in the side-session notes (`tracker-gemini-inventory.md`). Gemini was wrong in places: the B_ATTR_CHANGED notice never moved a new pose (row 5), a stale window pointer is caught by BLooper's own check (row 2, but a new window at the same address is not), and range selection does not call SelectionChanged per pose (row 24). Row 23 was worse than reported: icon view broke off its drawing at the first pose below the update area, and the pose list is not sorted by position, so freely placed icons could stay undrawn.
- **Crashes and races:** the periodic pose update locks the window through a BMessenger, not a pointer that may be freed (row 1). A drop checks that "src_window" is still the window of the drag's own messenger (row 2). archivefs no longer holds the volume lock while it unpacks a file or asks the registrar for a type, and read_dir returns many entries per call (row 14). The mount server reserves an archive slot and mounts without its lock (row 15). Two archive windows no longer build the shared Extract panel at once (row 13). A zip entry larger than INT64_MAX is skipped (row 16). No shared static `BStringFormat` is used from more than one thread (row 19). The scroll range is changed under the window lock (row 20). A paused copy no longer blocks later copies to the same disk, and only the copies waiting for that disk are woken (row 21). Extended pose info of the Disks icon is read where it is written, and its size is capped at 64 KiB (row 29).
- **Thumbnails:** the bitmap decoded from `Media:Thumbnail` was never freed (row 3); it is now scaled with the new `r5_bitmap_icon_scaled()` in libr5icons, on the CPU. A file thumbnailed in the same second as it was written counted as stale and lost its new thumbnail (row 4): the creation time is now at least one second past the modification time. The icon cache drops its global lock while it reads a file's attributes and decodes (row 7), and disk icons are cached again (row 6). Requests to the thumbnail helper go out in batches from one thread, not one thread per file (row 11). The helper no longer syncs its crash marker for every file (row 18). A PDF is opened once for Identify and Translate, and is drawn at the thumbnail size (256) instead of 1024 and scaled down twice; `R5_TRANSLATOR_EXT_MAX_SIDE` is the new translator field for that (row 26).
- **Speed:** a folder is read without the window lock: a chunk of 50 entries (or 300 ms) is read, its pose info and symlink targets included, and the window is locked once to hand it over (row 8). The 100 ms wait for the pose info of every new file is gone; a new file whose position arrives later moves when the attribute arrives (row 5). List view redraws a chunk once instead of a copy and a synchronous redraw per file (row 9). Finding a pose by node goes through a hash index in PoseList, built on the first search (row 10). Icon view drawing, the drag picture and clearing the selection walk the list sorted by position (row 23). A range selection is one redraw and one pass over the selection (row 24). Folder sizes count with a list instead of recursion, read many names per call with one stat each, find the folders above a change in memory (the rest on disk in a second thread, never on the window thread), keep at most 20000 sizes, and stop the counts a closed window was waiting for (row 12). The Mount menu shows the shares it got last time and asks again in the background, so an SMB mount does not hold the menu (row 28). `_IsMountPoint` is only asked for folders, not for every file of every folder load (found while reading).
- **Cleanup:** the directory list keeps its order when it is filled (row 31). An open archive is no longer listed as a disk in Copy to, Move to and the Disks menu (row 27). Rename many gives a file a name that another file of the same rename has now, and renames in an order in which a name is freed first; a cycle goes through one temporary name. So "2, 3, x" numbered again becomes "1, 2, 3", not "1, 3, 4", and undo and redo use the same order (row 22). The Network shares password field is `BAppearanceKit::BPasswordControl` with its eye; a stored password shows as the placeholder "Saved password" (row 32). `BPasswordControl` gets `SetModificationMessage()` for that, documented in `docs/LIBR5.md` and the R5Book.
- **Libraries:** `r5_bitmap_icon_scaled()` and `R5_TRANSLATOR_EXT_MAX_SIDE` in libr5icons (`docs/ICONS.md`, `docs/LIBR5.md`, R5Book icons-kit); `BPasswordControl::SetModificationMessage()` in libr5ui. libtracker now links libr5ui.
- **Deep folders (row 30):** copy, move, delete, restore and duplicate run on a thread with a 4 MiB stack instead of 256 KiB, and the folder walk stops at 512 levels: a path Haiku can name (1024 bytes) holds about 512, and one level of CopyFolder or RecursiveMove keeps about 1.5 KiB on the stack. A deeper folder is reported once, with "Error copying folder" or "There was an error deleting" and "Name too long", instead of crashing Tracker; a move stops with "Error moving". A delete no longer reports every folder above a file it could not delete as "Directory not empty"; the file itself is reported once, and the Delete or Empty Trash job once.
- **With #4983:** this branch contains #4983 (merged in, not rebased), so the two are built and tested together. The thumbnail helper reads one attribute to see whether a file already has a current thumbnail, and decodes the stored picture only when it says so; the full decode for every request is gone (row 18). A picture with nothing visible is then made again (row 17). A file the helper could not make a thumbnail of is kept in its failed list until the file changes, so Tracker's request every two minutes no longer decodes it again (row 17); out of memory is tried again. Tracker checks the visible pixels on the scaled B_RGBA32 copy, not on the icon, which may be in another color space.
- **Limits:** on a disk without attributes (thumbnails in the cache folder) the helper has no cheap check and makes a requested thumbnail again even if a request a moment earlier made it; Tracker only asks when it has none to show, so that is rare. A failed file is tried again only when it changes, also when a translator for it is installed later. libbe's `BDirectory::GetNextEntry` is not changed (ABI); the callers in Tracker read many entries per call instead.
- **Tested:** not built and not booted in this change; the lead builds it. `scripts/tracker-gemini-guest.sh` is the QEMU check (`TRTEST_GUEST=scripts/tracker-gemini-guest.sh python3 scripts/qemu-tracker-cleanup.py`): 2000 files in list and icon view, 50 new files in an open icon window, shift-select of 2000, rename many with a chain and its undo and redo, 200 thumbnails with the same-second case and Tracker's memory before and after 100 scrolls, a drop from a closing window, a zip of 2000 files, a Duplicate of a folder 600 levels deep (one error, Tracker keeps running), and a picture the helper cannot read lands in its failed list. Hardware, LAN and SMB were not tested.

## 2026-12-07 - Login: programs started from Deskbar open in your home folder

- **Problem:** on the 7 Dec 2026 stick boot (5625U), a Terminal opened from the Deskbar menu after Tracker had crashed seemed to run as root and could not run `boot-next`. A QEMU repro showed it was not root: `id` gave uid 1001, but the shell was in `/boot/system/var/root` (root's home, mode 0700), so the prompt read `/boot/system/var/root>` and everything in that folder was refused. The cause is the working folder, not the account. The uid 0 session launch_daemon chdirs to root's home (`LaunchDaemon.cpp:2161`), so Login, `r5-desktop` and every program they start inherit that folder. Tracker chdirs to `/boot/home` in its constructor (`Tracker.cpp:299-304`), so a program that Tracker starts never showed this. When Tracker is gone, Deskbar starts the program itself, and Deskbar's own folder is root's home. Full analysis: `generated/ROOT-AFTER-TRACKER-CRASH.md` (not in git).
- **What changed** (`distro/login/R5Desktop.cpp`): after the uid drop, `r5-desktop` changes to the person's home folder (`pw_dir`) before it starts the program, so the check runs with the person's own rights. If that fails, it logs and changes to `/`.
- **Limits:** this only fixes the working folder. The other root paths found while reading the code (registrar falling back to a uid 0 copy of an app, the Team monitor, the debug_server starting Debugger as root, launch_daemon trusting the job's user field, root-session desktop jobs) are in the report and are not changed here.
- **Tested:** not built and not booted in this change; the lead builds it. Expected check: with Tracker killed, a Terminal from the Deskbar menu opens with the prompt `~>`.
## 2026-12-07 - Network: DHCPv6 answers are checked before use (#4913, Janos Szenfner)

- Problem: the DHCPv6 client checked the message type and transaction ID,
  but it did not require the server DUID or the echoed client DUID that
  RFC 8415 sections 16.3 and 16.10 require. New transaction IDs were also
  only incremented, so the next 24-bit ID was easy to predict. A malformed
  option could be partly used, a status option shorter than two bytes was
  read as success, and an IA address was accepted even when it was not a
  usable unicast address or its preferred lifetime was above its valid
  lifetime.
- What changed: the commit of #4913 by Janos Szenfner as it is, with him as
  the author. Advertise and Reply messages without a Server Identifier,
  without the client's own Client Identifier, or with a truncated top-level
  option are ignored. Each new exchange gets a random transaction ID;
  retransmissions keep the same ID. Malformed status options fail instead
  of succeeding. Unspecified, loopback, multicast, link-local and IPv4-mapped
  or IPv4-compatible IA addresses are ignored, as are addresses whose
  preferred lifetime is greater than their valid lifetime. Unusable DNS
  server addresses are skipped; link-local DNS servers remain valid.
  `DHCPv6Client.cpp` carries his copyright line.
- Host test: `scripts/dhcpv6-host-test/run.sh` compiles the real `distro/network/DHCPv6Client.cpp` with the host `g++` against small stand-ins for the Haiku headers, and feeds `_HandleReply()` crafted Advertise and Reply packets: a valid Advertise and Reply, a wrong transaction ID, no server ID, no client ID, another client's ID, a truncated last option, a multicast and a link-local IA address, preferred above valid, a one-byte status option, DNS servers that must be dropped (`::`, `::1`, multicast, IPv4-mapped) next to a link-local and a global one, a Rebind reply, the client ID in our own Solicit, and 1000 transaction IDs.
- Review: the checks follow RFC 8415 sections 16.3 and 16.10. Two small points left as they are: a server DUID longer than 128 bytes (the RFC allows 130 with the type) does not fit `fServerId` and such an answer is now ignored instead of used; a random transaction ID can be 0, which nothing treats as special.
- Limits: this validates the messages the client uses; it does not yet
  check every option combination RFC 8415 allows in each message type.
- Tested: AMD64 `jam -q -j4 net_server` (by the contributor) rebuilt the DHCPv6 objects and linked `net_server`. Host test (Linux, `g++`): 15 of 15 pass with this change; the same test against the client on `main` before this change fails 9 of them, the new checks.
- Tested (7 Dec 2026, lead): `scripts/build-locked.sh` on main e31bfbae72c with this PR, #4981, #4982 and #4983 merged locally: jam and Mesa exit 0. QEMU/KVM boots on usernet: net_server ran without a crash, IPv6 got link-local and SLAAC addresses. QEMU's user network sends no DHCPv6, so the new checks did not run there; in one boot IPv4 DHCP got no OFFER (#4829, not this change).
- Not tested: no DHCPv6 server or relay, no malicious-packet test, no renewal, no real LAN (QEMU test: #4923). ARM64 and RISC-V not built.

## 2026-12-07 - Build: a build checks that nobody changed the shared tree in between

Problem: since the build speed change of earlier today, an apply gives a file whose content equals the recorded one its old time back, so jam does not build it again. That is only right when nothing changed the shared WSL tree between two builds. Twice today a session copied its own Tracker and mount_server files into the tree and ran jam by hand, not through `build-locked.sh`. The next build of another worktree wrote main's content back with the old time, jam kept the objects built from the other session's files, and the link failed on an undefined `OpenArchiveAsFolder`. Without such a link error the same thing can put code of another branch into an image unnoticed.

What changed: `tree-owner.sh begin` first compares the tree with the record (`scripts/tree_owner_status.py check`). Every recorded path must still have its recorded content, and no other path may be changed or new. If anything differs, those paths are put back to the Haiku git HEAD (or removed when untracked), the record is dropped, and every path the apply writes gets the time of now, so that build is a full one. The record (`tree_owner_status.py seal`) now holds every changed path of the tree, not only what the applies wrote, and `jam-r5-raw.sh` seals it again right before jam, after the version header, What's new and kdebug files it writes itself.

Limits: the check covers worktrees that have this change; a worktree on an older main still builds with the old `tree-owner.sh` until it takes main. The first build after this change finds the paths the old record did not list and is a full one.

Tested: in WSL on a scratch git tree (not the shared tree): a file changed by hand and a new file are found, put back and removed, and the record is dropped; a change of owner still puts back the earlier owner's paths; a file rewritten with the same content keeps its recorded time. No full build was run with it.

Mistake and fix (same day): the first full build with the check ended with 3 "changed" paths, the UVC webcam files an apply deletes from the tree. The record only held files that exist, so every deletion looked like a change from outside and every build would have been a full one. The record now notes a deleted tracked file as gone, and check only flags it when it is back. Tested on a scratch tree: a file the apply deletes passes the next check; the same file put back by hand is found.

## 2026-12-07 - Look: the default button like the others; Writan: a Format menu in Save as

- **Problem:** on the 7 Dec stick the owner saw Writan's Save as: a large blue Save button, and no way to choose the file format. Owner's decision: the default button looks like the other buttons everywhere, except Sign in; the format can be chosen in the save panel.
- **What changed (look):** `R5ModernControlLook` (also `R5ControlLook`, the same file with square controls) gives a default button the face and label of the other buttons; its frame line is a step darker (lighter on a dark face), so it stays recognisable, and Enter still presses it. A focused default button gets the accent line like any focused button. The white-on-accent label branch of `DrawLabel()` and the unused `accent_line_color()` are gone.
- **What changed (size):** the large Save button came from `BButton::MakeDefault()` (`distro/desktop/src/kits/interface/Button.cpp`): a button outside a layout (the file panel's Save) grew by a fixed 6 px for Haiku's default ring. It now grows by what the control look reserves for a default button (`GetFrameInsets` with and without `B_DEFAULT_BUTTON`): 0 in R5 and R5 Modern, Haiku's 3 per side (scaled with the font, as Haiku's own insets are) in Haiku's look. A layout button already had the same size. No libbe symbol added (a file-static helper).
- **Sign in:** unchanged. Login, the lock screen and the administrator prompt use `BAppearanceKit::BAccentButton`, which draws itself and does not go through the control look. QuickPreview's Open is also a `BAccentButton` and also stays blue (an explicit accent button, not the look's default button).
- **What changed (Writan):** new `SavePanel.{h,cpp}`, the shape of Haiku's Icon-O-Matic `SavePanel` (a `BFilePanel` that is also a `BHandler` in its window, a `BMenuField` on the button row, `SendMessage()` adds the choice to `B_SAVE_REQUESTED`). The menu lists ODT, DOCX, RTF, plain text and the R5 document, each only when a translator writes it (the R5 document always). Choosing one puts its extension on the name; on Save the menu chooses the writer and replaces a known extension that was typed. The menu starts at the file's own format, else at the last choice (`save format` in Writan's settings, ODT at first). Without the menu (a panel without "text view") the extension picks the format as before.
- **Docs:** `docs/design/THEMING.md`, R5Book `appearance-themes.html`, `docs/WRITAN.md`.
- **Test tooling:** `scripts/save-format-guest.sh` (new guest script); `scripts/writan-roundtrip-qemu.py` takes `R5_WRITAN_SIGNIN_SHOT=<name>`, a screendump of Sign in once it is drawn, before the first Enter.
- **Limits:** the new menu strings have no translations yet (catalog context `SavePanel`). Haiku's other looks (Haiku, Be, Flat) are unchanged and still draw their default ring. A live switch of the control look while a non-layout button is default keeps the size it got under the old look. Not tested on hardware.
- **Tested (7 Dec 2026, `build-locked.sh`, QEMU on a private image copy, screenshots in `generated/default-button/`):** three builds (the first stopped on the stale Tracker objects below, the second on my own missing `BDocumentKit::` in `SavePanel.cpp`, the third passed) and five QEMU runs of `scripts/save-format-guest.sh`; the extra runs only fixed the test's clicks and its Sign in shot. Final run: StyledEdit's save panel shows Save with the size and colour of Cancel and a darker frame line (`02`); the first-start Welcome's default "Try R5" is plain the same way (`01`); Writan's Save as shows Format with OpenDocument text and `Document.odt` (`03`); the menu lists ODT, DOCX, RTF, plain text and R5 document (`04`); choosing Word document makes the name `Document.docx` (`05`), Enter writes `/boot/home/Document.docx` of type `application/vnd.openxmlformats-officedocument.wordprocessingml.document` (3249 bytes); a new document's Save as starts at Word document, `Document 2.docx` (`06`), and Writan's settings hold `save format`. An earlier run chose Rich text by a wrong click and saved `Document.rtf` as `text/rtf`. Sign in's screen through Deskbar's Switch user keeps its blue accent button (`07`, "Unlock" because the account is already signed in). Not tested: Haiku's look (the 6 px growth there is computed now, not fixed), dark mode, a non-12-point font, hardware.
- **Build note:** the first build failed to link `libtracker.so` on objects another worktree had built in the shared tree (its archive-folder work); the main sources put back were older than those objects. I gave the Tracker, mount server and Settings objects an old time and built again. Details for the lead in the side-session notes (`tree-owner-stale-objects.md`).

## 2026-12-07 - Tracker: no crash on a mouse move, a Writan document keeps an icon, Arrange automatically follows the window width

- **Problem (7 Dec stick, `generated/boot-5625u-60`):** Tracker crashed in `IconCacheEntry::IconHitTest()` when the mouse moved over icons; a `Document.odt` saved by Writan showed no icon at all; with Arrange automatically on, nothing moved, also not after the window was made wider.
- **What changed:**
  - **Crash:** `BPose::_IconRect()` with `BRect::Contains()` lets the point reach the icon size, one row or column past the bitmap, and the alpha test read past the buffer. `IconHitTest()` now maps the point from the drawn size into the bitmap, checks it against the bitmap bounds, and uses `BytesPerRow()` for B_RGBA32 and B_CMAP8 (MIT snippets in the Haiku file).
  - **No icon:** a thumbnail whose alpha is 0 everywhere draws as nothing, and the icon cache keeps it as the icon. New `libr5icons` call `r5_bitmap_has_visible_pixel()` (`docs/ICONS.md`, `docs/LIBR5.md`). Tracker treats such a thumbnail (attribute or cache) as none and shows the type icon; the thumbnailer helper and Writan's `write_preview()` do not store one (Writan removes an old one); the conflict question shows the file icon. The shipped calls `r5_file_thumbnail_bitmap()` and `r5_file_set_thumbnail()` are unchanged.
  - **Arrange automatically:** the menu path (item to the pose view, `kGridSettings` to Tracker, notice back, `_ArrangeSoon()`) is correct on paper; the arrange sorts in the window's own "Arrange by" order, which on the stick may have been the order the icons already had. What was missing: a wider or narrower window never re-flowed. `BContainerWindow::FrameResized()` now posts `kArrangeAfterResize` to the pose view when the width changes.
  - **No holes when arranged (owner's choice A, 7 Dec):** a name wider than one grid cell made `PlacePose()` skip the next cell. In icon view a name is now shortened to its cell (grid width minus 8, `BPoseView::IconLabelWidth()`) with a middle "…" (`TruncString`, `B_TRUNCATE_MIDDLE`, as list columns do); the full name is the pose view's tooltip on hover. The order already follows the window's "Arrange by".
  - **Wider cells (owner test, 7 Dec):** "Document.docx" was cut to "Docu…docx". An icon-view cell is now at least as wide as about 12 characters (12 times the width of "n" in the plain font, plus 8), so the name gets that width; the left offset grows so the first column's names stay in the window. Wider cells rather than wider names keep the grid without holes.
  - **Writan does not write over a file whose name says another format:** a Save of "Document.txt" holding a Word document opens Save as instead, where the Format menu sets the extension (as Icon-O-Matic does), so the name, the type and the contents agree.
  - **A selected shortened name shows whole (owner, 7 Dec, as Windows does):** in icon view the whole name of a selected icon is wrapped onto more lines under the icon (after a space, `-`, `_` or `.` where one fits, at most five lines, the last cut with "…") and drawn over whatever lies below, in the selection colours of the name in its cell. It only covers: the icon keeps its place and nothing is arranged again. `BPoseView::_SyncLabelOverlays()` compares the covered areas before every draw and after the direct draws (a click, Select all, the start of a rename) and redraws what was covered and is no longer, so no text stays behind; the name being renamed is not covered. The tooltip stays.
  - **Writan document with the generic icon:** Writan replaced the file and set `BEOS:TYPE` afterwards, so Tracker could see the file without a type. New libr5ui call `r5_replace_file_typed()` (`docs/LIBR5.md`) sets the type on the temporary file before the rename; Writan saves with it.
  - **Review fixes (Gemini review of the Tracker stack, the two rows about this change, checked in the code):** the `ASSERT` on the point at the top of `IconHitTest()` fired on exactly the edge point and is gone (the bounds check covers it); `r5_file_thumbnail_bitmap()` returns `NULL` for a stored thumbnail that draws as nothing, so the thumbnailer helper, which skips a file that already has one, makes it again instead of keeping the blank one forever; a window being resized posts at most one rearrange request at a time instead of one per step.
  - **Empty .txt:** a new document saved empty from Writan as .txt is 0 bytes; ICU finds no character set in no bytes, so R5's text translator refused it and StyledEdit said "Unsupported format". An empty file is now an empty UTF-8 text (`distro/translators/stxt`, MIT snippet). The owner's test then showed the same for a short text ("sdfsfsdfa", 9 bytes): ICU finds no character set in a few bytes either. Text with no detected character set that is valid UTF-8 (ASCII included, no NUL; a character cut off at the end of the 8 KiB read is allowed) is now read as UTF-8. The grey page on such a file is Writan's own page preview.
  - **Deskbar** changes to the person's home at start, as Tracker does, so a program it starts while Tracker is not running (the menu then targets Deskbar, which launches in its own team) begins there. The `r5-desktop` part of the working-folder fix is in #4982.
  - `docs/design/TRACKER-2027.md`: the owner's archive choices of 7 Dec (rows 15 to 18, #4972 to #4977).
- **Tests:** `scripts/tracker-icons-guest.sh` (with `scripts/trcopy.cpp` commands `thumb`, `thumbinfo`, `arrange`, `refsto` and `scripts/make-icons-test.py`): mouse sweep over every icon edge, blank / page / no preview ODT, arrange with a new file and a narrower window, long names (hover, and selected by click, Escape, rubber band, a click on empty space, Select all, type-ahead, the arrow keys and rename), the owner's steps on the home folder, and a Terminal from Deskbar with Tracker killed.
- **Tested:** not yet. Desk-reviewed only; the lead builds and runs it (with #4982). The cause of the blank preview on the stick (drawing off screen on the GPU path) is unproven; QEMU cannot show it.

## 2026-12-07 - Tracker: a zip opens like a folder (#4902, TRACKER-2027 step 6)

- **Problem:** a double-click on a zip started Expander; there was no way to look into an archive, copy one file out of it or unpack it from Tracker itself, and no shared archive code for other programs.
- **What changed:**
  - **Archive Kit** (new, MIT): `libr5archive.so`, header `R5Archive.h`, namespace `BArchiveKit`, source `distro/archive`. `BArchive`, `BArchiveEntry`, `BArchiveWriter` and `BArchiveRoster`; formats are add-ons in `add-ons/ArchiveReaders`, found the way `BTranslatorRoster` finds translators; writer options are a `BMessage`. `BArchiveEntry` itself refuses `..`, absolute paths and links that point out of the archive (`B_NOT_ALLOWED`); `GetNextEntry()` skips them. Documented in `docs/LIBR5.md` ("Archive Kit") and R5Book `archive-kit.html`.
  - **Zip add-on** on the one miniz in `distro/third_party/miniz` (no second copy): reads and writes; at most 100000 entries; an entry is never written past the size its header gives (a zip bomb gives a read error, not a full disk); a temporary file must leave 512 MB free in `/tmp`. One R5 function was added at the end of `miniz.c` (`r5_zip_set_last_attributes()`, MIT snippet) for the Unix mode of a written entry.
  - **archivefs**: a read-only userlandfs module. The mount_server mounts a zip for the person who asks on its admin port (the kernel names the sender), only a zip that person may read, at `/boot/system/var/r5-archives/<uid>-<n>` (0700, owned by the person). userlandfs starts one server per instance name; the name is `archivefs:<uid>`, so each person gets a server of their own, which drops from uid 0 to the person's uid, gid and groups before it opens the zip: a zip someone made is never parsed as root. Folders are 0700, files 0600 (plus the owner's x bit), so another person cannot get in by an entry_ref either.
  - **Unmount:** Tracker releases the volume when the last window on it closes; the mount_server unmounts it as soon as no file in it is open, retrying every 3 seconds on a thread of its own, and also when the Tracker that asked is gone (crash, kill, log out).
  - **Tracker:** a double-click (or Enter) on a zip opens it as a read-only folder (by the file type, so an OpenDocument or Word file still opens in its own program). The count line shows the zip mark and "read-only". Drag out (or Copy to) unpacks; File > Extract all… asks for a folder and runs through the copy queue; a drop into the zip is refused with "A zip opens read-only. To change it, unpack it first." The mount has no desktop icon and no Deskbar entry. Expander stays in Open with.
  - **Settings, Archives** (System, "Archive formats you can open and create"): per format Unpack, Pack, Open as folder and Fast / Normal / Maximum (`BAppearanceKit::BSegmentedControl`), stored in `~/config/settings/r5/archives`, icon in `module_icon()`.
  - Fix in passing (`FilePanelPriv.cpp` copied into `distro/desktop`, MIT snippet): `TFilePanel::SetSaveText()` now calls `AdjustButton()`. A save panel opened for the first time with a name filled in by the program kept its default button gray until a key was pressed; every program with a save panel had this.
- **Tested (7 Dec 2026, QEMU, AMD64, whole `build-locked.sh` build from this branch):** `scripts/zipfolder-guest.sh` with `scripts/zipfolder-root.sh`, `scripts/make-zipfolder-test.py` and `scripts/trcopy.cpp` through `scripts/qemu-tracker-cleanup.py`. Results in `generated/zipfolder-qemu/` (notes and screenshots):
  - Enter on test.zip mounts it within 1 s; window title test.zip, zip mark and "read-only" in the count line; contents and the link as in the zip; `touch` in it: "Read-only file system"; no desktop icon.
  - Another person (uid 2001, run by `trcopy as`): `ls`, `cat`, and an entry_ref open of the root and of an inner folder all give "Permission denied". The userlandfs server runs as `archivefs:1001`, the person, not as root. The person's own entry_ref open works.
  - Copy out: the copy is the same as the file in the zip. A drop into the zip shows the alert, nothing is written.
  - Extract all: the whole zip unpacked in 1 s, `diff -r` against the mount is the same, the link kept.
  - Crafted zip (`../escape.txt`, `/abs.txt`, `sub/../../up.txt`, links out and an absolute link, a 1 MB entry whose headers say 100 bytes): the folder shows only `ok.txt`, `fine-link`, `out/x.txt` and `bomb.bin`; reading `bomb.bin` fails; Extract all asks "Error copying file bomb.bin: Bad data", and after OK nothing landed outside the target folder.
  - Unmount: with the evil window closed and a file of test.zip still open, test.zip stays mounted; 2 s after that file closes nothing is mounted and the mount points are gone. After `kill -9` of Tracker with a zip open, the mount is gone within 2 s.
  - Settings, Archives fits the 1030 by 610 window without a scrollbar.
- **Mistakes on the way:** Enter first opened Expander (Tracker's own open adds a `TrackerViewToken` message, which skipped the hook); `/abs.txt` was listed as `abs.txt` (the zip add-on now refuses a leading slash); a synchronous `BAlert::Go()` for the refused drop blocked the window; folders at 0555 let another person in by an entry_ref (now owner-only); the unmount pulse was a `BMessageRunner` that never fired in the mount_server, so a busy mount was never tried again (now a thread); the first Extract all panel kept its button gray (the `SetSaveText()` fix above). The build needed `<image.h>` for `image_id`, the archivefs add-on links `userlandfs_server` for the caller's uid, and the package vendor must be "Haiku Project" for the HaikuRepository check. Eight builds and four boots.
- **Limits:**
  - `df` shows the zip's mount, so another person can see that a zip is open, and its mount point name; not its name or contents.
  - While another person is shown (Switch user), the hidden Tracker keeps its windows, so the mount stays, closed to others.
  - Only zip. Pack (create an archive from Tracker) and the compression levels are stored but not used by Tracker yet.
  - The QEMU mouse drag does not reach Tracker as a drag; the test sends `kCopySelectionTo`, which runs the same `BPoseView::MoveSelectionInto()` as a drop.
  - The other person in the test is uid 2001 made by `trcopy as`, not an account from Users & Accounts.
  - The count line is narrow, so "read-only · n items" is cut off.
  - Not tested on hardware, not on ARM64 or RISC-V.
  - Seen in passing, not from this change: the folder size column shows "â" for the dash (`WidgetAttributeText.cpp`, a double-encoded "–"), and the mount_server's other `BMessageRunner` (the USB owner update after Sign in) may have the same problem as the old pulse; both are follow-ups.

## 2026-12-07 - IOMMU: the Linux reference capture, prepared (#4719)

- **Problem:** AMD-Vi round 1 (`docs/design/IOMMU-RESEARCH.md`, answer 8) needs a Linux reference from the reference machine before any code. The 30 Nov Linux material is from an `amd_iommu=off` boot and has no IVRS bytes, no AMD-Vi lines and no IOMMU registers.
- **What changed:** `scripts/hw-trace/iommu-capture.sh` (copied to the data stick as `iommu.sh`) captures, per boot, the raw and decoded IVRS, dmesg, the IOMMU PCI config space, Linux's `cap` and `features`, the IOMMU registers through `/dev/mem`, debugfs device table entries when the kernel has them, the IOMMU groups with their domain type, `/proc/iomem`, the display's `DCHVM_RIOMMU_CTRL0`/`STAT0` and, if `state-dump.py` is on the stick, the whole display state. It says PASS, FAIL or SKIP per item. `scripts/hw-trace/ivrs-decode.py` decodes the IVRS (IVHD 10h/11h/40h with device entries, IVMD). `scripts/hw-trace/iommu-check.py` puts the files on the stick (`--prepare`, LF endings) and reads the result back on the pc. The stick card is section 7 of the design document: three boots (`iomem=relaxed`, `iommu=pt iomem=relaxed`, `amd_iommu=off iomem=relaxed`). The third boot gives the IOMMU state the firmware hands over, which was not measured.
- **Limits:** no mmiotrace of the IOMMU start: the driver is built into the kernel and starts before a shell exists. In its place the end state per mode and the hand-over state. Whether the Arch kernel has `CONFIG_AMD_IOMMU_DEBUGFS`, and whether `/dev/mem` reads of the claimed range work with `iomem=relaxed`, shows only on the machine.
- **Tested (7 Dec 2026):** `bash -n`; a run in WSL from the prepared stick folder (no IVRS, no GPU: the items FAIL or SKIP, no hang, `status.txt` written); `ivrs-decode.py` on a hand-made table with every entry type; `iommu-check.py` on the WSL output. Not run on the reference machine.

## 2026-12-07 - Build: after another session's build, only rebuild what changed

- **Problem:** since the 16 Nov 2026 fix, `scripts/tree-owner.sh end` gave the time of now to every path an apply wrote whenever another worktree had built last in the shared WSL tree. With 3 or 4 sessions building in turn, almost every build was a full one: 13,813 jam targets, about 7.7 minutes.
- **What changed** (`scripts/tree-owner.sh`, `end` only): `end` now records a SHA-1 and the modification time of every recorded path (`.r5-tree-owner/hashes`, next to the lock). jam runs right after `end`, so the objects are built from exactly that content. At the next `end`, a path this apply wrote with the same content as recorded gets its recorded time back. A path with other content, or with no record, gets the time of now, so it is newer than any object built from the old content. That is the 16 Nov guarantee, and it now also holds for the same owner. A path that `begin` put back to HEAD and that this apply did not write again keeps the time of now from `git restore`. Hashing the ~2,400 paths takes about a second. This was chosen over comparing in every `apply-*.py`, which would have meant changing some 60 scripts.
- **What changed** (`scripts/pin-mesa-packages.sh`): the two repository files and the R5 packages in `download/` are written only when their content differs, so their time stays. `package_repo` leaves `hpkg_repo_header.reserved1` uninitialized (`RepositoryWriterImpl.cpp`, `hpkg_repo_header header;` on the stack), so two writes of the same repository differ only in bytes 45 to 48, and the comparison skips those four bytes. The first branch of the HaikuPorts update now writes `r5-haikuports.repo.new` with `r5-haikuports.repo.new.info`, because `package_repo update` reads the info next to its output file.
- **Tested (7 Dec 2026, real build lock held for the whole run, whole `build-locked.sh` builds, @r5-raw):** worktree A = `main` cf67a6656e plus this change, worktree B = `main` 23bf0b1dcf (14 files in `distro/` differ, among them `Compositor.h`, `SkiaPainter.h`, `r5_oom.h` and `r5_speed_stats.h`).
  - Before (old script): B after another session 13,813 targets, 462 s; A after B 13,813 targets, 458 s.
  - After: A again (first run, no record yet) 9,220 targets, 224 s; B after A 1,551 targets, 163 s (12 paths changed, 2,358 kept); A after B 1,551 targets, 167 s (12 changed, 2,360 kept).
  - With the repository files written only when they differ (second run, lock held, 5 builds): the same worktree twice in a row 1,289 targets, 146 s (2 paths changed, 787 kept); A to B 1,551 targets, 183 s. `r5-haikuports.repo` and `r5-opengl.repo` kept their time over those builds. A real change of the repository (its info text changed in B) gave `r5-haikuports.repo` a new time, and so did the change back. The 10 package infos were still made on every build because of `haiku-revision` (see below), so this part does not lower the target count yet.
  - 16 Nov case: `Compositor.h` differs between A and B. In both directions the sources that include it but did not change themselves were compiled again (`Desktop.o`, `ServerWindow.o`, `View.o`, `Window.o`, …) and `app_server` was linked again after the new `Compositor.h` time. `r5_oom.h` and `r5_speed_stats.h` rebuilt `vm_page.o` and `system_info.o`, the kernel was linked again (`KernelLd`), and so were the 223 kernel add-ons.
- **Other reasons the tree rebuilds, checked, not changed:**
  - `r5_os_version.h`: `jam-r5-raw.sh` writes it on every build with the minute of the build date, so `AboutSystem`, `Aomi`, `settings_about` and `settings_information` are compiled and linked again on every build. That is small.
  - `r5_kdebug_level.h`: written only when its content changes (`cmp`), and after `end`, so `tree-owner.sh` neither records nor removes it. It costs a whole kernel rebuild only when a build switches between debug and release.
  - "haikuports cache missing": `pin-mesa-packages.sh` wrote `download/r5-haikuports.repo` and `r5-opengl.repo` again on every build, and copied every R5 package into `download/` again. Every package's `-package-info` depends on the HaikuPorts repository file (`PackageRules`, `UpdatePackageInfoRequires`). Fixed in this change, see below.
  - `generated.x86_64/build/haiku-revision`: every `-package-info` also depends on it, and `apply-overlay.sh` and `jam-r5-raw.sh` write it on every build, so the 10 system packages and the image are still made on every build. Writing it only when it differs was tried in the last measurement round and broke the build. jam then saw the tree's `.git/index` (which `tree-owner.sh begin` and `git status` update) as newer, ran `determine_haiku_revision`, and that fails in the R5 tree. A follow-up: pass `-sHAIKU_REVISION` to jam as `build-image.sh` does, so jam takes the revision without the git index, and only then write the file when it differs.
- **Limits:** a path that `jam-r5-raw.sh` writes after `end` (`r5_os_version.h`, `r5_whatsnew.txt`, `AboutSystem.rdef`) is recorded with the apply's content, but the script always writes those again with the time of now, so the record does no harm. Not tested: ARM64/RISC-V trees (the script is the same).

## 2026-12-07 - Tracker: PDF files show their first page (#4903)

- **Problem:** a PDF showed the generic document icon in Tracker, Quick Preview had nothing to show, and ShowImage could not open it. Step 1 of `docs/design/TRACKER-2027.md` (section 4, owner choice 7).
- **What changed:**
  - New Translation Kit add-on `PDFTranslator` (`distro/icons/pdf/`, MIT, the shape of `VideoFrameTranslator`): it reads a PDF and gives `B_TRANSLATOR_BITMAP` of the first page, 1024 pixels on the long side, white background. It honours `B_TRANSLATOR_EXT_DOCUMENT_INDEX` and adds `..._DOCUMENT_COUNT`, as the TIFF translator does, so ShowImage shows "1 / 2" and can ask for other pages. Fonts come from the system and user font folders. Calls into PDFium are serialised with one lock.
  - Nothing changed in Tracker, the thumbnailer or Quick Preview: they already use the Translation Kit. The thumbnailer already had the red PDF label (#D63A2F, `docs/ICONS.md`).
  - PDFium chromium/8206 (commit `9469fd74d1`, BSD-3-Clause), built by R5's own recipe in `distro/pdfium/` (pins, fetch, build, pack, patches, `COMPAT.md`) with the Haiku cross compiler, linked statically into the translator. AGG renderer. Left out: V8 and XFA (no JavaScript, no XFA forms), Skia, PartitionAlloc, the Rust codecs, and **brotli (off for now)**, so a PDF that uses brotli streams draws those parts empty. FreeType, ICU 74, libpng, libjpeg-turbo and zlib are the system libraries; HarfBuzz is 14.2.0, the same version as Writan's. lcms2, OpenJPEG, AGG, abseil, Highway, libyuv, fast_float and dragonbox are bundled.
  - The static library and headers are the build package `pdfium_devel-8206.0-1` (role `pdfium` in `distro/packages/packages.sha256`, from the GitHub release, not in git). `scripts/pin-mesa-packages.sh` unpacks it for jam.
  - Licences: `docs/PDFIUM-LICENSE-REPORT.md`, the texts in `LICENSES/`, `THIRD_PARTY_NOTICES.md`, `docs/LICENSING.md` and the License info page.
- **Size:** `PDFTranslator` is 3.6 MB in the image (3,629,281 bytes; 3.2 MB stripped). It exports no PDFium symbols.
- **Tested, run 1 (7 Dec 2026, QEMU, AMD64, one whole `build-locked.sh` build, one boot, `scripts/pdf-thumbnails-guest.sh` with `scripts/pdf-test-files.py`, `generated/pdf-qemu/`):** a folder with a one-page PDF, a two-page PDF, a broken PDF, a cut-off PDF and a text file named `.pdf`. The thumbnailer wrote `Media:Thumbnail` for both good PDFs and none for the three bad files. Quick Preview showed the first page of the poster PDF. ShowImage opened the two-page PDF on page 1 with "1 / 2". The broken PDF in Quick Preview and the cut-off PDF in ShowImage crashed nothing. Open after this run: no picture of the thumbnails, Page Down did not turn the page, and the guest hung at `hey ShowImage quit`.
- **Tested, run 2 (7 Dec 2026, after review: one more whole build of the branch rebased on main, one boot, `generated/pdf-qemu-2/`):**
  - **Thumbnails with the label:** both thumbnails were read back from the image after the run (`bfs_shell`, `cp -a`, the WebP of `Media:Thumbnail`). The poster PDF gives a 91x128 picture of its first page, the two-page PDF a 128x91 picture of "Page 1"; both have the red PDF label at the bottom left (`thumb-a-x4.png`, `thumb-b-x4.png`). This is the stored picture that Tracker draws, not a screenshot of the Tracker window: the enlarged folder window in the run showed an empty view, because the icons lay outside the visible part after the resize.
  - **Page 2:** ShowImage has no Page Down binding for pages. The next page is Cmd+Right (`MSG_PAGE_NEXT`, `ShowImageWindow.cpp`), and the translator was already right: ShowImage sends a 1-based `B_TRANSLATOR_EXT_DOCUMENT_INDEX` and reads back `..._DOCUMENT_COUNT`. With Cmd+Right ShowImage showed "Page 2" with "2 / 2" (`pdf-showimage-2.png`). No code change.
  - **The hang:** on the cut-off PDF ShowImage shows its own alert "No translator found", and `hey ShowImage quit` waits for it. The guest script now quits a program in the background and kills it after 5 seconds; the run reached its end. The last note lines were lost because the harness stops QEMU on "done" before the guest's writes reached the disk; the script now runs `sync` first (not yet run). The checks were done on the image instead: no crash report on the Desktop, no crash in the syslog, and Tracker still in the Deskbar on the last screenshot.
- **Not proven:** a screenshot of the Tracker window with the thumbnails in it. Not tested on real hardware, ARM64 or RISC-V. Pages after the first in Quick Preview are still to come.
- **Mistakes on the way:** the first whole build failed at the translator link on `ft_adobe_glyph_list`: a hand-written GN stub for FreeType skipped PDFium's `DEFINE_PS_TABLES_DATA`. Now a small `pkg-config` answers for the build package's FreeType and PDFium takes its normal system-FreeType path. An earlier PDFium build broke on a missing `stdint.h` because another session's jam rewrote the cross sysroot; `build-pdfium.sh` now holds the build lock.

## 2026-12-07 - Skia CPU: menus without flicker, scrolling without stale pixels, the window buffer double buffered

- **Problem:** with drawing on the processor (Skia raster, `gpu false`), the 7 Dec stick (boot 2) showed three faults. Menus flickered when they opened or an item was hovered. Scrolling in Writan left stale pixels. The R5 pebble in the About R5 header drew as an empty grey bar. (1) The compositor reads a window's buffer whenever it composes, and a raster window drew straight into that buffer, so a compose in the middle of an update showed a half-drawn menu item. A new buffer was cleared memory, shown at once, which was a black flash when a menu opened. A window that Skia draws on the GPU does not have this: its run hands over finished pictures, and an update is held. (2) `SkiaDrawingEngine::CopyRegion()` reported only the clipping the last view left behind as changed (`Draw(this)`), while Haiku's `DrawingEngine::CopyRegion()` shows every rectangle it copied, whatever the clipping. The screen kept the old pixels where a scroll had moved them.
- **What changed:** `WindowHWInterface` is double buffered for a window that draws on the CPU, as Haiku's own `HWInterface` can be: the window draws into a `WindowBackBuffer`, and `InvalidateRegion()`, `Invalidate()` and `CopyBackToFront()` copy that part into the buffer the compositor reads. An update reaches the buffer at `EndUpdate()` (or after 100 ms, as a GPU window's run). A buffer is shown only once something drawn was copied into it (`WindowBuffer::IsShown()`). `CopyRegion()` copies the region it is given and shows what it touched at once (`Draw(engine, region)`), as Haiku does.
- **Mistake and fix:** the first build of this change crashed app_server in QEMU when the first-boot window closed (`SkiaTarget::~SkiaTarget`, an overwritten object). The likely cause is in the change: `InvalidateRegion()` now writes memory, and `Window::EndUpdate()` calls it holding only its window, while the compositor can take a hidden or closing window's buffer away (`SetBuffer(NULL)`, eviction); the copy could land in freed memory. The copy and `SetBuffer()` now share a lock (`fShowLock`), the old back buffer lives until the drawing engine moved to the new one, and `~WindowTarget()` drops the raster surface before the back buffer it wraps. The crash was not proven to come from this race (no registers saved); the next run saves the debugger's report if it happens again. Root cause on paper in the PR.
- **About R5 pebble:** the raster gradient and coverage path reads as correct; the grey bar is BCard's panel colour under the pebble, which fits a compose in the middle of the header's update (the pebble is animated). The double buffer covers it: the QEMU run shows the pebble drawn on the page.
- **Limits:** a window that draws on the CPU uses twice the window memory (its buffer and its back buffer). The back buffer counts in the compositor's window memory budget; over the budget the window stays single buffered (the old behaviour, with the flicker), and an eviction frees both buffers. A window drawn on the GPU has no back buffer. Speed not measured.
- **Tested (7 Dec 2026, QEMU, Lavapipe composes, Skia raster draws):** build 1 (without the lock fix) crashed app_server as above. The lead built d066726dae7 (merged with main and #4922) and ran `scripts/qemu-skia-cpu-fixes.py` (script at b537951c5db): twelve windows opened, resized and closed with no crash, window memory 8 MB (4 MB back buffers) before and after; the Edit menu in Writan complete in all 12 shots after it opened and in all 42 while the pointer moved between two items, no black; Writan scrolled over the picture and back, slowly and fast, with the top as before (3 and 53 pixels differ, the caret); the About R5 pebble drawn. The first run of the script failed on the script itself (it took the whole document for the menu, hovered disabled items and missed the stripes), fixed in b537951c5db. Not on the reference machine.

## 2026-12-07 - Skia CPU: the review findings of #4939

- **Problem:** Gemini's review of Skia CPU (#4939, `docs/reviews/SKIA-CPU-CHECK-2026-12.md` on `r5/skia-cpu-review-2026-12`) found five crash or hang paths, two leaks and two cheap speed items. All nine were checked in the code and are real.
- **What changed** (`distro/app_server/skia/`, `distro/app_server/Compositor.*`):
  - Crash or hang: `OnGpu()`, which other windows' threads call (`skia_offscreen_sync()`, `skia_offscreen_lock_source()`), no longer leaves a lost device and no longer locks a target; only the drawing thread does, and `_LeaveLostGpu()` checks again under the lock (1). `fGpu` is read and written as one word, and the waits (`_WaitForTicket()`, `_PauseAndWait()`, `WaitForPendingWork()`) use the device read while the locks were held, so the compositor's move can no longer leave them with NULL (2). A raster surface that fails lets go of the old window buffer before that buffer is freed (3). A desktop whose own move onto the restarted shared device fails no longer abandons that device for the other desktops; the device-wide branch of `_TurnOff()` only acts on the device the others use now (4). When the restart cannot make a new device, the other desktops are told and go to Painter instead of waiting on a dead draw thread (5).
  - Leaks: `_TurnOff()` lets go of every Skia window's buffer, surface and scratch at once, as the eviction does (6). A window that goes raster because it is larger than the device's images leaves the device: its target is removed, its recorder deleted after the run, and nothing waits for that device any more (7).
  - Speed: a raster window's scratch surfaces cover only the area drawn and grow when needed, instead of two full-window surfaces per window (8). A gradient on a raster window no longer makes a ramp bitmap, a ramp image and a runtime shader that the C++ blend never reads; the shader is made only when the blend falls back to it (9). The mask and bitmap planes of `render_shader()` are read by the blend, so they stay.
  - Out of scope: finding 10 (duplicated engine state, `sCpuLock` and `sTypefaceLock`).
- **Tested (7 Dec 2026, QEMU/KVM, AMD64, 4 CPUs, 1280x800, Lavapipe with Skia CPU, own image copy, deleted afterwards; one whole `build-locked.sh` build):** a lean guest script (owner: keep the run short), about 5 minutes after Sign in.
  - Resize of the 256-op blocker window twice while its picture drew (6.6 s per picture): window resized, no hang, no crash.
  - `app_quit_stress` 256 (40 teams, 16 at a time): PASS, 22.9 s, hung 0, stale ServerApps 0, app_server team unchanged.
  - `window_stress` 60 s, 4 threads: PASS, 1625 windows.
  - app_server RAM (`listarea` every 10 s): 144 MB after Sign in, 183 MB at the peak of `window_stress`, 179 MB at the end.
  - No crash in the syslog (the two lines are debug_server's hand-over to the shown desktop at start-up).
- **Not proven:**
  - The GPU failure ladder did not run in this boot. `gpu_draw_fail` only fails a Skia run with work, and Skia CPU windows put none on the device, so the switch does nothing there. A second boot with `gpu_draw_raster false` was stopped; the owner accepted the ladder run of #4939 ("gpu draw restart 1: skia cpu", then "gpu draw restarted on skia cpu"). Findings 4 and 5 need two desktops and a failing restart, which QEMU does not give.
  - The window_stress and `app_quit_stress` 256 numbers are not compared with #4939's (another host load, a 60 s instead of a 120 s window_stress).
  - RADV: not tested (no GPU in QEMU); the USB stick follows.

## 2026-12-07 - FAT: names that start with a dot, and no old name in other capitals after a rename or delete (#4949, #4950)

- **Problem (#4949):** the FAT driver refused every name whose only dot is the first character: `.dotfile`, `.DS_Store`, `.Trashes`, `.hidden` could not be created, made as a folder, or renamed to (`Operation not supported`, `Invalid Argument`, `fat: invalid FAT file name`). Windows, macOS and Linux all write these names to FAT as long names.
- **Problem (#4950):** after a rename or delete on FAT, a spelling of the old name in other capitals could still open the old file, and creating a file under that spelling failed with "File or Directory already exists". `dosfs_walk` put every found entry into the VFS entry cache under the name exactly as the caller typed it. FAT matches names without regard to case (and ignores trailing dots and spaces), but the entry cache compares bytes, and rename/unlink removed only the one spelling they were given.
- **What changed** (R5 snippets, MIT, in `distro/kernel/src/add-ons/kernel/file_systems/fat/`):
  - `support.cpp`: `is_filename_legal()` no longer has the 8.3 rule "names with only an extension are not allowed". Such a name gets a long name entry and a short name that `unix2dosfn` already generates without the leading dot (`.DS_Store` -> `DS_STO~1`, `.Trashes` -> `TRASHE~1`), the same result as Linux vfat and Windows. `.`, `..` and `...` stay refused because they hold only dots. The same check guards create, mkdir and rename.
  - `bsd/fs/msdosfs/msdosfs_lookup.c` is now copied into `distro/` (`scripts/apply-kernel-bugs.py`): `msdosfs_lookup_ino()` is a wrapper of the new `r5_msdosfs_lookup_ino_stored()`, which also returns the found entry's name as a directory read shows it (the long name when its checksum belongs to the entry, else the short name through `dos2unixfn`). `msdosfs_conv.c` gets `r5_winChkNameStored()`, `winChkName()` that also hands back the long name it compared.
  - `kernel_interface.cpp`: the entry cache holds only the stored name. `dosfs_walk` caches a lookup only when the name matches the stored name byte for byte (and `.`/`..`); unlink, rmdir and rename forget both the name given and the stored name of the entry; create, mkdir and rename cache the new name only when it is stored as given (no trailing dot or space). A lookup in other case goes to disk each time, like a lookup that is not cached.
  - Fix in passing: `dosfs_unlink` returned the status of `entry_cache_remove`, so a delete of a name that was not in the cache reported `B_ENTRY_NOT_FOUND` although the file was gone.
- **Why this choice for #4950:** Linux makes its dentry cache case-insensitive for vfat (case-insensitive hash and compare), so one dentry covers every spelling. Haiku's entry cache has no such hooks and compares bytes. Removing "all variants" on rename/unlink would need a list of every spelling that was ever cached, which the cache cannot give. Caching only the stored name keeps the cache exact with no new bookkeeping; the cost is a directory scan for lookups in a spelling that differs from the disk, which programs that use names from a directory read never make.
- **Tested (7 Dec 2026, QEMU, AMD64, build from this branch):** `scripts/fat-names-guest.sh` with `scripts/fat-names-root.sh` and `scripts/fat-rename.c` through `scripts/qemu-tracker-cleanup.py`, as the signed-in person (uid 1001), on a 16 MB FAT16 disk mounted with `uid 1001 gid 100` like the mount_server does, in the root folder and in a subfolder: touch/mkdir/write of `.dotfile`, `.DS_Store`, `.Trashes`, `.dotdir`, `.hidden`, `..x`, `.x.tmp`; `...` refused; renames to and from dot names; case-only renames (`.dotfile` -> `.DotFile`, `Trip 1.jpg` -> `trip 1.jpg`) with every spelling opened before and after; a rename away, after which no spelling of the old name is found; delete, then create in other case (`Report.txt` -> `rEPORT.txt`) with all four spellings opened before and after; a delete and an rmdir through a spelling other than the stored one; a trailing dot (`trail.` is stored as `trail`); remount and listing. 195 checks passed, 0 failed. Then `fsck.vfat -n` (dosfstools 4.2) on the disk image: exit 0, no errors; `mdir -a` lists each dot name with a generated short name (`DOTFIL~1`, `DS_STO~1`, `TRASHE~1`, `HIDDEN~1`).
- **Mistakes on the way:** the first build failed (`MAXNAMLEN` is not visible in `msdosfs_lookup.c`; now `R5_STORED_NAME_SIZE` in `direntry.h`). The first QEMU run's checks were void because the script's `check` reused the folder variable. In the second, GNU `mv` itself refused the case-only renames ("are the same file") before calling `rename()`, so the test uses a small `rename()` tool (`scripts/fat-rename.c`).
- **Limits:** not tested on exFAT (another driver) or on a real USB stick; not tested on FAT32 or FAT12 (same code path). Node monitor messages still carry the name as the caller typed it. Tracker's workarounds from #4934 (`.tmp` temporary names, case-only rename in place) stay; they are no longer needed for FAT.

## 2026-12-07 - Skia CPU: windows draw with Skia on the processor when there is no GPU (#4939)

- **Problem:** without a usable GPU every window drew with Skia on Lavapipe: a recording per window, a run on the CPU device, a copy into the window buffer. The `app_quit_stress` blocker picture took 24.9 to 49.4 s that way, and app_server used 1.2 to 2.6 GB. The December audits left five items for the owner (3.1, 3.7 and A3-3; 1.15; A3-1 and A2-3; 2.10; 4.2 and A4-1), and the owner decided them on 6 and 7 Dec.
- **What changed (plan option B, `generated/SKIA-CPU-SPEED-PLAN.md`; RADV and Painter in Safe mode do not change):**
  - Windows and offscreen bitmaps on a CPU device draw with Skia's raster backend straight into their own memory; Lavapipe only composes. `gpu_draw_raster false` in the radeon_hd settings keeps the old Lavapipe path as a test switch; it is not a user setting (audit 4.2, A4-1).
  - `SkiaRasterBlend.cpp`: the R5 blend and gradient shaders (`kR5BlendSkSL`, `kR5GradientSkSL`) in C++ with the same integer arithmetic, used on raster windows instead of Skia's SkSL interpreter. It writes straight into the window memory (no destination copy), skips pixels without coverage, and computes a gradient per row from Painter's 256-colour ramp. One blocker op went from about 75 ms to a few ms.
  - A window larger than the device's images draws with Skia raster, not Painter (A3-1, A2-3; owner: "Skia CPU voor dat venster").
  - Focal radial gradients draw with their focus (2.10; owner: "Juist tekenen"); r5-draw-compare marks the off-centre cases "differs on purpose", because Painter draws them centred.
  - A bitmap drawn from an offscreen window that draws on the same GPU no longer waits up to 5 s under the window lock (1.15).
  - After a GPU failure the desktop restarts once, then draws with Skia CPU; only a failure there ends in Painter (3.1, 3.7, A3-3; owner: "1x herstarten, dan Skia CPU").
  - A long picture lets go of the Desktop's locks while it waits for the GPU (A1-1), and on raster every 20 ms (`_YieldIfLong`), so moves, resizes and new windows get through.
  - Test tools: a race run in `scripts/skia-direct-guest.sh` (drags, resizes, workspace switches and minimize during the picture, with `app_quit_stress` 256 alongside), a drag measurement, the GPU failure ladder in the log, `app_quit_stress --workspaces` and `APP_QUIT_STRESS_MINIMIZE`, drags in `scripts/qemu-stability-tests.py`.
- **Cause of the hang in the first raster run (`app_quit_stress` 256: 12 programs past 300 s, one stale ServerApp):** the guest script's kill read the wrong `ps` column, so the 2048-op blocker of the step before kept playing. On raster before the C++ blend one picture took about 150 s with the Desktop's read lock held and no pause, and every program that opened or closed a window waited behind it for the write lock. Fixed on both sides: the test kills its blockers (`9202c32ccdb`), the C++ blend makes the picture fast (`42d60b7fc5e`, `37b1e7d307c`), and `_YieldIfLong` lets waiting windows through (`daaffbb7267`). Every later run: 0 hung.
- **Tested (QEMU/KVM, AMD64, 4 CPUs, 1280x800, own image copy, deleted afterwards; logs in `/home/nickr/r5os/skia-runs/`, not in git).** Painter and Skia raster booted side by side as one pair, under the same host load (1 other QEMU, 2 builds waiting for the build lock):

  | | Painter | Skia raster |
  |---|---|---|
  | Blocker picture, 2048 ops | 21.1 s | not done within the 60 s window (with `gpu_debug` and r5-draw-compare before it); 14.8 s in a run without `gpu_debug` (2 other QEMUs) |
  | `app_quit_stress` 2048 (40 teams, 4 at a time) | 72.7 s, 0 hung | 52.6 s, 0 hung |
  | `app_quit_stress` 256 (40 teams, 16 at a time) | 31.3 s, 0 hung | 40.0 s, 0 hung |
  | Race: 256 during drags, resizes, workspaces, minimize | 148.0 s, 0 hung | 45.9 s, 0 hung |
  | `window_stress`, 120 s | 3509 windows | 3067 windows |
  | Drag frame, compose median | 8.0 ms | 6.4 ms |
  | app_server RAM | 50-210 MB | 30-248 MB |

  - r5-draw-compare, raster against Painter: 455 of 508 in four boots (the shader path before the C++ blend and three with it), the same FAIL lines each time, so 0 new. The FAILs are thick strokes, pattern edges, text, bilinear and transformed bitmaps; the focal cases are marked on purpose.
  - No stale ServerApp, no crash in any run. The race run's two "crash" lines are debug_server's hand-over to the shown desktop at start-up.
  - The GPU failure ladder ran once in QEMU: "gpu draw restart 1: skia cpu", then "gpu draw restarted on skia cpu".
  - The old Lavapipe path (`gpu_draw_raster false`, an earlier boot): blocker 27.1 s, app_server 1.2 to 2.6 GB.
- **Not proven:**
  - Fewer windows in `window_stress` and the slower `app_quit_stress` 256 on raster: the raster side of the pair also ran `gpu_debug` and r5-draw-compare. Reading the code, the window setup on raster is cheap (`WrapPixels` without a copy, the same buffer path as Painter). Open in #4958.
  - The blocker time with both sides under the same load and without `gpu_debug`.
  - A restart on RADV after a GPU reset: not provable in QEMU.
  - VirtualBox did not run (dropped by the owner); the USB stick is next and will be the first check outside QEMU.
  - Not tested: real hardware, RADV, ARM64, RISC-V.
- **Mistakes found by the runs:** the guest script's kill missed the blocker; StyledEdit was started by name outside the PATH and `hey` found nothing; the harness read the "stab: drag-frame" result line as a drag command. All three are fixed in the scripts.

## 2026-12-07 - Login: a slow start no longer ends the session at Sign in

- **Problem:** on a busy or slow computer the first Sign in could fail although nothing was wrong. Writan's report ("`screenmode 1280 800 32` hangs in QEMU") turned out to be this: screenmode does not hang; the person's session was gone after the first Sign in. Login gave app_server fixed times: 10 s to create the person's desktop, 10 s plus a 30 s check to switch to it, and 8 s each for Tracker and Deskbar to reach the roster. While Lavapipe compiles its Skia shaders at start (40 to 108 s in QEMU), app_server can need longer: the Sign in desktop waits for its last Lavapipe frame before it hides (`Compositor::SetHidden`), and a desktop create waits behind the same work. Login then stopped the session's teams and showed Sign in again, or (create) failed the sign-in with "Operation timed out" although app_server made the desktop after all.
- **What changed** (`distro/login/LoginApp.cpp`, `LoginApp.h`, R5 snippets):
  - A create or switch request that gets no answer in 10 s is no longer a failure. Login asks app_server for its desktop list (`AS_R5_DESKTOP_INFO`), which app_server answers under the desktop lock that a create or switch holds, so the answer is the state after that request. Login acts on that answer: the desktop is there, or shown, or not.
  - Login stops waiting only when app_server no longer works: after 30 s in which its team used less than 0.1 s of processor time it logs "app_server did not answer in N s and did no work in the last 30 s, giving up" and fails as before. It never hangs with app_server.
  - Tracker and Deskbar get 8 s without progress instead of 8 s in all: while a team started from `/system/Tracker` or `/system/Deskbar` for that person still uses the processor, Login waits ("still starting" in the session log).
  - On a failed sign-in, Login switches back to Sign in only when app_server still shows (or may show) the person's desktop.
- **Tested (QEMU/KVM, AMD64, one whole build with `scripts/build-locked.sh` per code change, image copies, at most 3 QEMUs on the host):**
  - Plain main (2340ef6f290), 10 normal boots: 9 fine, 1 cut off by the test's own time limit. The Sign in desktop needed 68 ms to 12.1 s to hide; in one boot the switch answered only after 10 s and the 30 s check kept the session.
  - Slow setup, the same for both images: QEMU pinned to one host core next to one or two busy loops, Enter every 3 s from 15 s, so Sign in falls in the shader warm-up. Plain main: 2 of 9 boots lost the first sign-in ("Login: sign-in of uid 1001 failed (Operation timed out), stopping its teams", the desktop create took longer than 10 s); the other 7 signed in after the slow part (create 0.1 to 6.7 s). Fix: 8 boots, 4 with a slow create (12.3, 16.2, 16.2 and 32.7 s), all 4 kept; none failed.
  - Fix without the create change, 10 normal boots with 2 QEMUs on the host: every session kept. Switches of 40 s and 58 s, which plain main ends, were waited for and kept; in one boot the switch was still running after 70 s (Lavapipe still compiling, app_server busy) when the test stopped at its 90 s limit, with Tracker, Deskbar and the session's shell alive.
  - The session log shows "starting: /system/Tracker found" and "/system/Deskbar found", so the program match works; "still starting" was not needed in these boots.
  - Final image (the PR head on main d6325a579b1, one whole build), one QEMU of mine at a time, switch limit 300 s: 6 boots, every session kept, screenmode returned 0 in all 6. In one boot the first switch took 59 s during the shader warm-up; Login logged "still switching" every 10 s and then "app_server answered after 48 s ... it shows desktop 1001". Plain main ends that session at 40 s. The other 5 signed in after the warm-up (0.9 to 3.1 s).
  - Second person, twice on the final image: the administrator signs in and starts three busy loops in its session; then a standard account signs in (1.6 and 4.8 s), the desktops switch back and forth (2 to 41 ms), and the standard account logs out ("logout: SIGTERM to 2 teams of uid 1000"). Sign in came back, and the administrator's session stayed alive and unlocked. The test adds the account to `passwd` and `shadow` in the image before boot: an account made with `useradd` has a locked password, and editing the shadow file afterwards does not reach the registrar, so Sign in did not list it.
- **Not tested:** real hardware. A test that stopped app_server with `kill -STOP` did not reach the sign-in and is not counted; a stopped app_server does no work, so the 30 s rule ends that wait on purpose.
- **Limits:** the switch itself stays as slow as app_server is: Login now waits for it instead of ending the session. On QEMU with Lavapipe a first switch during the shader warm-up can take more than a minute; making that switch fast is app_server work (the Sign in desktop's last frame waits behind the warm-up's shader compiles), not part of this change. A stopped or hanging app_server still fails the sign-in, after 30 s without work.

## 2026-12-07 - Writan round 8: equations, reasons for failed edits, review #4933 and its check

- **Problem:** Writan kept an equation from Word or LibreOffice as text it could not change, and had no way to write one. An edit that could not be made returned NULL, so Writan could not say why. Review #4933 (`docs/reviews/WRITAN-2026-12.md`) found 104 problems in Writan, the Document Kit and the translators; Gemini's check of the fixes (#4940, `docs/reviews/WRITAN-ROUND8-CHECK-2026-12.md`, a review of c6560c3b976) found 47 more (N1-N47) and four partial fixes.
- **Equations (part f, c6284ad8c3c):** `BEquation` and document format version 7 in `libr5doc` (`docs/LIBR5.md`, R5Book `document-kit.html`), with the equation tree ported from craft-libs and WordCraft (linear format, Math AutoCorrect, Office Math, presentation MathML, WordCraft's editing rules). Writan lays equations out on the OpenType MATH table through HarfBuzz (Noto Sans Math, OFL-1.1, added), draws them inline, and edits them in place: Insert, Equation (Option-Command-=), the caret in the structure, build-up on Space, a context menu with the structure actions, and the Equation tab. DOCX reads and writes `m:oMath` and one-line `m:oMathPara`, ODT a formula object; the rest stays kept as before. `BDocument::_CopyShared()` now copies kept parts.
- **B31 (aefa35d4339):** a `BDocumentEdit` factory returns an edit whose `InitCheck()` gives the reason; `Do()` returns it without touching the document; NULL only when memory runs out. Writan shows the reason, except `B_BAD_VALUE`.
- **Review #4933, by area:** 1.1-1.27 lost or damaged work (c42979adddf); 2.1-2.19 hostile files (6338f0d77bc); 3.1-3.14 crashes and threads (34464ad39ba); 4.1-4.22 wrong results (c6560c3b976); 5.1-5.13 speed (71d0eddb5cb); 6.1-6.9 API and rules (2f3652f6dd6); tests for the hostile files and guest steps (91ab029886c). Each commit names its ids and what was done.
- **Check of round 8, each id fixed fully unless noted:**
  - 8fbdf5e7f16, encodings and styled text: 1.23 (the StyledEdit translator decodes with ICU in one pass; `BTextEncoding::Decode()` flushes on every call), 3.4 and N26 (no `BApplication` in the translators: new `GetFlattenedStyledText()` and `SetToFlattenedStyledText()`), 4.21 with N12, N34, N35, N36 (RTF code pages: whole runs decoded, an escaped backslash or brace joins a double-byte character, raw UTF-8 only without a code page, `\title` and `\author` in the document's code page). N33 not a bug: `BTextEncoding` is merged into `libbe` through `locale_kit.o`; to be confirmed by the build.
  - bd9ae3a6fa6, `libr5doc` out of memory and equations: 3.11 (with N27 in 2f3652f6dd6 and N44 in the docs), N14 (`copy_section()` checks `BSection::InitCheck()`), N28, N29, N30, N43 (library part), N45 (equation copies and calls catch `bad_alloc`), N8 (MathML counts toward `kMaxKeptBytes`), N24 (equations before a place counted by ID).
  - 157e740f8af, equation readers and writers: N1, N2, N3, N4, N9, N10, N11, N16, N17, N21, N22, N23, N47 (OMML and MathML checks, caps, `BEquation::WasCut()` and the "equation parts" note), N46 (the WordCraft snippets name the ArtCraft Team and the WordCraft contributors).
  - 5d66c138b0f, fonts and equation layout: 2.17 (`FontRef`: the layout holds its own HarfBuzz reference, the font cache is bounded, the outline cache is keyed by face, size and face bits), N31 (immutable fonts, one units font per face under the lock), N41, N19, N18 (every argument counts against the node limit), N20 (inline object sizes clamped).
  - ffe4c7148ec, editing equations and the layout: N5, N6, N7, N25, N38, N39, N40, N42, N43 (PageView part), N32 (equations cached per id, size, colour and font, and dropped when no text shows them), 2.18 (`a:alpha`, `a:shade`, `a:tint` clamped), 4.5 (a heading stays with a table, picture, shape, chart or text box after it), N13 (`join_part()`, also for the column break and hyphenation), N15, N37.
  - This commit, docs: N44 (`docs/LIBR5.md`: `BEquation`, format version 7, the equation calls, `BSection::InitCheck()`, the flattened styled text, `StyleRevision()`, `DataHash()`, the look masks, `kMaxSharedEntries`, the out-of-memory rule).
- **Limits:** see "Limits in round 8" in `docs/WRITAN.md`: only DOCX and ODT carry equations, a display equation of more than one line stays kept, paste into an equation takes plain text up to 20000 characters, equations are not mirrored in right-to-left text. The `.doc` translator (part g) is not in this round. One new translatable string ("This text is too long to paste into an equation.") and one new "can't keep" label need the catalogs.
- **Tested:** AMD64 built from the worktree with `scripts/build-locked.sh` on 7 Dec 2026 (one held lock: the image, then `WritanHostileTest`); the built `Writan` was checked to hold the round 8 code. The first build failed on four round 8 mistakes (a NUL byte in `SymbolWindow.cpp`, `BTextRun` without its namespace in `PageView.cpp`, `last` declared twice in `DOCXReader.cpp`, two string literals broken over a line in `HostileTest.cpp`) and on `generation` in `Font.cpp` from main (#4943, the same fix as #4945); the STXT translator's catalog step lacked the ICU headers. All fixed. Mistake: three builds were run as `build-locked.sh WritanHostileTest`, which builds only that target, so their copied `r5-os.image` was another session's; caught because `Writan` lacked the new texts, and not used for any result. QEMU (KVM, std VGA, own image copy, `scripts/writan-hostile-qemu.py`): the hostile set gives 53 ok and no FAIL, `equation-deep.docx` (20000 nested fractions) and `equation-matrix.docx` (1100 rows of 66 cells) among them; fuzz odt 470756, docx 319287, rtf 633899, r5doc 4591060 tries, 0 hung. Writan in the same run: the quadratic formula from DOCX is drawn as a fraction with a root and a power; the cut matrix shows the note "Writan can't keep equation rows, columns or nesting over the limit"; Merge cells, delete in a table, select all and delete, two windows and the link alert run to `writan: done`. The guest's Table menu and Merge cells places were fixed (they predated the Layout menu). Not a Writan failure: in 5 of 10 boots the session ended after the first Sign in, before the guest's `screenmode` (no Tracker, Deskbar or guest shell in the kernel debugger's `teams`); a main bug, followed separately.
- **Two equation bugs found in QEMU and fixed (7 Dec 2026):** (1) Insert, Equation and Option-Command-= did nothing. `BDocumentEdit::InsertEquation()` added the equation to the document but inserted its U+FFFC through the paste path, which looks the equation up in the temporary fragment, did not find it and dropped the character; the caret stayed at 0 and Writan never entered the equation. Now the equation goes into the fragment and the paste copies it like a pasted equation (`DocumentEdit.cpp`). (2) Typing after a built fraction went into its denominator (a/b, Space, x^2, Space gave a/(bx²)): `ToLinear()` wrote a fraction followed by a letter without a separator, so building up again read them as one operand. Now any structure ending in a bare operand gets a space before a letter, digit or period, as scripts already did (`EquationTree.cpp`). A host check of 18 structure kinds followed by `x`, `2`, `.5` and `,3` reads back the same except the limit, which becomes a function applied to the letter, as in Word (#4957).
- **Final run (7 Dec 2026, head of #4937, one boot, QEMU KVM, own image copy):** the hostile set gives 56 ok and no FAIL, including the new `insert equation` (field in the text, caret after it) and `equation typing` (a/b, x², α side by side); fuzz odt 376175, docx 149051, rtf 588729, r5doc 4018947 tries, 0 hung. Screenshots: Insert, Equation (sent as `qieq` to the window) and then typing a/b, x^2 and \alpha builds up to a/b x² α; Escape, Return and Option-Command-= start a second equation where y^3 becomes y³. The host was loaded by other sessions' builds and QEMUs: in this run the shots of `equation.docx`, the cut matrix and the empty equation's hint were taken before the window was drawn (the guest now waits longer). Those three were seen in the earlier runs of the same day: the quadratic formula drawn with a fraction, root and power, the matrix note, and "Type equation here.".
- **Not tested:** the Equation tab's structures and formulas, editing an equation opened from a file, ODT equations made by LibreOffice, printing an equation (#4956); ARM64 and RISC-V. Open limits: #4955 (a very tall matrix), #4957.


## 2026-12-07 - File cache read-ahead: rerun with the out-of-memory killer

- Rerun 4 (7 Dec 2026): this branch with main and #4951 merged in, so with
  the killer that stops when closing cannot help. One whole build with
  `scripts/build-locked.sh`, one boot in QEMU (KVM, 12 CPUs, 4 GB,
  Lavapipe), `scripts/speed2-measure.py --label main-4951`. Up to two other
  QEMUs of the #4951 tests ran on the host at the same time, so the times
  are slower and are not compared. Not the reference machine.
  - The run finished ("speed2: done"). app_server stayed team 136 from start
    to end, and no program entered the debugger.
  - `app_quit_stress` with the picture blocker: PASS, 150 of 150 teams in
    325.4 s, no failed starts, none hung, no stale ServerApps. Without the
    blocker: PASS, 200 of 200 in 24.5 s. Memory did not run short, so the
    killer did not act.
  - `window_stress`: PASS, 4,508 windows in 121.2 s.
  - Cold copy: 198.1 s plus 2.3 s fsync. The read-ahead started about 8,190
    reads of about 262,000 pages, the whole file, as in runs 1 to 3. Warm
    copy: 108.8 s plus 1.5 s fsync.
  - Not proven: why the 3.2 GB of run 3 did not appear this time (issue
    #4962). `app_quit_stress` sizes its blocker picture by time: here 128
    operations took 4.6 s, in the #4951 speed2 runs 256 operations took
    10.0 s.
  - Log: `generated/speed2/main-4951/` (not in git).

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

## 2026-12-07 - Kernel: the out-of-memory killer stops when closing programs cannot help (#4951)

- **Problem:** in the speed2 rerun on main with #4944 included, `app_quit_stress` left about 3.2 GB in use. The killer closed 86 small teams in about 290 s (the largest was Tracker, 34 MB). None of them held the memory. Its log skipped protected teams, so the log did not say who held it.
- **What changed** (`distro/kernel/src/system/kernel/vm/vm.cpp`, `headers/private/kernel/r5_oom.h`, R5 snippets, MIT; `docs/KERNEL.md`, "Out of memory"):
  - **The log names the holder:** once per episode, the three largest teams (protected ones included), the memory in teams that may be closed, in all teams, and what is committed from the memory that cannot go to swap.
  - **Gain of a close:** measured 1 s after the closed team's address space is gone. It counts the change in each memory pool plus everything reserved from it since, by anyone (`vm_try_reserve_internal()` counts every reservation it grants), minus what the largest protected team grew by.
  - **The killer stops closing teams** in three cases: a protected team took what a close gave back (it stays the holder while it is the largest team); a close did not help while a protected team is the largest; three closes in a row did not help.
  - **While memory is held:** a reservation gets `ENOMEM` at once. A fault on memory that was never reserved (a stack, `MAP_NORESERVE`) ends in SIGSEGV. A fault short of a page-mapping object, kernel waits and protected teams keep their bounded 10 s wait.
  - **Test setting** `r5_oom_test_protect <name>` (off by default) and `oom-measure.py --protected-hog N:MB`.
  - The notification server's Dutch texts are no longer drafts (approved by the owner).
- **Mistake fixed in the same PR:** the first version held the memory whenever the largest protected team held more than all closable teams together, and counted only memory granted to programs that had waited. In the first protected-hog run, app_server's 837 MB was read as holding the memory, and a close was read as giving back 0 MB (the other small teams took it at once). So all 12 small teams, and a new thread whose TLS touched a fresh stack page (thread 563), got SIGSEGV. In the speed2 run that followed, the registrar crashed on the early error. Fixed in `03bdcca1ca1`: decisions on evidence only, every grant counted, protected teams keep waiting.
- **Limits:** the 3.2 GB after `app_quit_stress` is in no team (134 MB in all teams, 218 MB committed from the memory that cannot go to swap). The killer now stops after 3 useless closes, but it cannot free that memory; issue #4962. `app_quit_stress` itself aborted on `pthread_mutex.cpp:154 mutex->owner == -1` while every reservation was refused. That happened in its own process, which the killer had not closed; the cause is not found.
- **Tested (7 Dec 2026, WSL, AMD64):** whole build of `03bdcca1ca1` with `scripts/build-locked.sh`. QEMU/KVM on private image copies, not hardware:
  - protected hog, 6 teams of 60 MB, swap off, 2 GB: PASS. 1 small team closed ("gave back 65 MB; protected team oom_hog grew by 64 MB"), then the killer stopped. The hog got the error (exit status 3), 5 of 6 small teams stayed alive, none got SIGSEGV, and app_server and the registrar kept their team.
  - regression, two hogs with swap off, Dutch, 64 GB request: PASS. Exactly the 2 hogs were closed, there were 2 notifications, and app_server and the registrar kept their team.
  - speed2, 4 GB: the killer closed Tracker, Deskbar and net_server (16, 14 and 7 MB back), then stopped by rule 3. app_server stayed team 138, and the registrar did not crash. `app_quit_stress` FAIL (2 teams in 330 s, 1 hung, 3 stale ServerApps).
  - `0dbfb663fb7` changes only the log text and was not built on its own.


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
