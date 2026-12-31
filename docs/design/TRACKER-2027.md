<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Tracker 2027

Design, 4 Dec 2026. This covers four Tracker improvements the owner chose to design first: quick preview, folder size, file work (a zip as a folder, renaming many files at once, the copy queue and its conflict question) and more thumbnails. The owner said "bouw het" on 4 Dec 2026. Steps 1 to 4 landed in #4915; step 5 (Quick Preview) is described under section 1, "Built so far". Step 6 (a zip as a folder) is built, see section 3a, "Built so far".

Mockups: `tracker/` (light and dark, glass and no GPU, font 12). `tracker/tracker.html` shows every state; the PNGs are drawn from it.

## The frame

Tracker keeps its Haiku and BeOS feel. In #4821 the owner rejected a Finder-style Tracker, so there is **no sidebar, no breadcrumbs, no tabs and no toolbar**. Every new piece is a Tracker window, an alert, a status bar or a menu item, in the shape Tracker already uses. Icons on a grid is #4877, built on 6 Dec 2026 apart from this design (`CHANGELOG.md`, "Tracker - icons on a grid").

- Windows have the yellow Haiku tab and the 1 px line. Colours are R5 Modern light (A1) and dark (A2) from `docs/design/THEMING.md`.
- Glass (R5Book, `appearance-effects.html`, "Window effects"): only the chrome is glass, meaning the menu bar, the count line, the preview frame and the alerts. File lists and the previewed picture or page stay opaque, like Writan's page. In the CPU mode (no GPU, Safe mode) the same areas are the plain theme panel. A window asks for glass with `BAppearanceKit::set_window_glass()` and draws over it with `B_OP_ALPHA`.
- Sizes come from the font (`be_plain_font`, 12 in the mockups) and Haiku spacing. Colours come from `ui_color()`.
- Document icons follow the Writan rule (owner, 4 Dec 2026; `docs/ICONS.md`, "Document icons"): Haiku's PDF page without its flag, with a coloured format label. **PDF gets red `#D63A2F` with the label "PDF".** A thumbnail of a document keeps that label at its lower right, so a PDF and a Word file still look different.

## Owner's choices (4 Dec 2026)

| # | Question | Choice |
|---|---|---|
| 1 | Quick preview window | A normal yellow-tab window, not a floating glass panel |
| 2 | Folder size | Worked out automatically in the background; can be turned off |
| 3 | Double-clicking a zip | Opens as a read-only folder; Expander stays available |
| 4 | Conflict question | Replace, Skip, Keep both, with "Do the same for the other N files"; Esc stops |
| 5 | Copy queue | One job at a time per disk; a job to another disk starts at once |
| 6 | Renaming many files | In place with a pattern (F2), no separate window |
| 7 | PDF engine | PDFium (BSD-3-Clause), as a translator, after a license report |
| 8 | Thumbnails on other disks | Cache for NTFS, FAT and exFAT; none on network shares |
| 9 | Documents in quick preview | Text with its styles now, real pages once Writan's layout is a shared library |
| 10 | How someone who doesn't know Space finds the preview | A preview button on the file under the mouse: the two squares of the BeOS zoom box, as an outline without a plate (owner, after first seeing an eye and then a round button). Space stays as the shortcut; no menu item and no hint line |
| 11 | How archives are read (6 Dec 2026) | An **Archive Kit** shared by everyone, with one add-on per format, as the Translation Kit has one translator per picture format. Zip first; tar, 7z and rar later as add-ons |
| 12 | Packing as well as unpacking (6 Dec 2026) | Yes: an add-on says per format whether it reads, writes or both. rar only reads |
| 13 | Showing the formats (6 Dec 2026) | A Settings page **Archives** under System: per format what it can do and an "Open as folder" check box (on for zip) |
| 14 | Compression options (6 Dec 2026) | Per format on the Archives page: Fast, Normal or Maximum, and "Solid" for 7z. A program passes options as a `BMessage`, as with translators; without options the kit uses the choice from Settings. No encryption in the first version |
| 15 | More archive formats (7 Dec 2026) | On libarchive, after a license report (#4972), then one pull request per format: the tar family, with tar.gz, tar.xz, tar.bz2 and tar.zst, read and write (#4973); 7z read and write, with Solid (#4974); rar read only, never with unrar (#4975); cab read only (#4976) |
| 16 | Open as folder for new formats (7 Dec 2026) | On by default for every new format; Expander stays in Open with |
| 17 | One compressed file without tar (7 Dec 2026) | `.gz`, `.xz`, `.bz2` and `.zst` on their own are not in this round |
| 18 | Disk images (7 Dec 2026) | A double-click on an `.iso` mounts it read-only as a real disk, with the iso9660 and UDF driver R5 already has, not through the Archive Kit (#4977) |
| 19 | The tar family on the Archives page (7 Dec 2026) | Five rows: Tar, Tar.bz2, Tar.gz, Tar.xz and Tar.zst, each with its own "Open as folder" and compression |
| 20 | 7z and Solid (7 Dec 2026) | libarchive's 7z writer is always solid: "Solid" is shown on and gray |
| 21 | Order of the formats (7 Dec 2026) | Alphabetical by name |
| 22 | A drop into an archive window (7 Dec 2026) | The alert names the archive: "\"Photos.tar.gz\" opens read-only. To change it, unpack it first." |

## 1. Quick preview

### What the person sees and does

- Rest the mouse on a file: a **preview button** appears on its icon: the two squares of the zoom box in the tab, drawn as an outline, without a plate. On a picture the lines are white with a thin dark edge so they show on any colour; in list view they are in the text colour (in list view, at the end of the name), with the tooltip "Preview (Space)". Click it and the preview opens. Clicking the file itself still selects it, as always. On a touch screen, where there is no hover, the button shows on the selected file. The button is how anyone finds the preview; Space is the shortcut for people who know it.
- Or select a file and press **Space**. A window opens with the yellow tab and the file's name. It shows the file large: a picture, a video that plays, a PDF page by page, a text file, or a document as text with its styles.
- The bar at the bottom has **‹ ›**, "5 of 10", what the file is (size in pixels, length, pages and words, size and date), and one main button, **Open with <app>**: the file's preferred application, as Tracker's Open would choose.
- **Space** or **Esc** closes the window. **←** and **→** (and the ‹ › buttons) step through the files of the folder. With more than one file selected, they step through the selection only. The selection in Tracker moves along, so closing leaves the last file selected.
- **Enter** does what Open with does. The window can be moved and resized, and remembers its size.
- While you are typing a name to jump to (type-ahead), Space types a space, as now. Space previews only when no type-ahead is in progress.
- A folder shows its icon, its size (from section 2) and how many items it has. A file the preview cannot show gets its icon and details: the same window, never an error.
- A video plays with sound from the start. A click pauses it, and the bar gets a position slider. Audio is a cover (or the icon) with the same slider.
- Writan documents, ODT, DOCX and RTF first appear as text with their styles (bold, headings, lists) in a white column. Once Writan's page layout is in a shared library (a Writan round, `docs/design/WRITAN.md`, "Quill writes the Tracker preview"), the preview shows the real pages, as in `previewdoc-dark-glass.png`.

### Built so far

4 Dec 2026, step 5: the program, Space in a Tracker window (also on the Desktop and in open and save panels, which share `BPoseView`), the preview button on the file under the mouse, ‹ › and the arrows, the place in the window ("5 of 10"), the details line, Open with and Enter, Space and Esc to close, the remembered window size, and the Tracker selection following the preview. Pictures, a video's first frame (the video frame translator), text, documents as styled text, folders and anything else as its icon with details.

Not yet: video and audio playback (a video shows its frame and length, audio its icon and length), PDF pages after the first in Quick Preview (ShowImage turns the pages), the button on the selected file for a touch screen (Haiku has no call that says a touch screen is the only pointer), and the folder size for a folder reached with the arrows (Tracker passes it only for the file the preview opens with; the item count is always there).

6 Dec 2026: closer to the mockup. The bar and the light frame around the picture have the colour of the window edge, the whole picture is fitted inside that frame, ‹ › are ordinary buttons with a chevron (`R5_GLYPH_BACK`, `R5_GLYPH_FORWARD`) as tall as Open with, and the window opens next to the Tracker window it came from (Tracker sends that window's frame as `r5:window_frame`). The chrome is glass, as in the rule above: the window edge, the bar and the area around the picture (owner, 6 Dec 2026); without the GPU it is the plain theme panel. In the QEMU run of 4 Dec a glass bar looked darker than the glass window edge; that is followed up as a Lavapipe finding, not by dropping the glass. The preview button is not shown on folders (owner, 6 Dec 2026).

### Where it lives

A small program, **Quick Preview** (signature `application/x-vnd.R5-QuickPreview`, `distro/apps/quickpreview`), started by Tracker with the files as `B_REFS_RECEIVED` and the index of the current one. It reports back to Tracker which file is current, so the selection follows. A separate program keeps a codec or a PDF crash out of Tracker. It also loads the Media Kit, PDFium and the Document Kit only when someone previews, not in every program that has a file panel. Open and save panels (`BFilePanel`, built from Tracker's code) get Space the same way.

### Inventory

| Piece | Existing class or call | Gap |
|---|---|---|
| Preview button on hover | `BPose` drawing and `BPoseView::MouseMoved()` (hover is already tracked for the drag outline); the two zoom squares as a line glyph, by libr5icons' line glyph rules (`docs/ICONS.md`, "Line glyphs") | Draw the button on the pose under the mouse (and on the selected pose with a touch screen), hit-test its click before the pose's own click, tooltip |
| Space in a Tracker window | `BPoseView::KeyDown()` (`distro/desktop/src/kits/tracker/PoseView.cpp`). Space today only feeds type-ahead filtering | Space when type-ahead is empty: send the selection to Quick Preview |
| The window, tab, glass | `BWindow`, `BAppearanceKit::set_window_glass()` (libr5ui) | none |
| ‹ › buttons, Open with | `BButton` with `r5_button_set_icon()` (libr5icons, `R5_ICON_BACK`, `R5_ICON_FORWARD`); `BAccentButton` (libr5ui) for the main button | none |
| Preferred app for "Open with" | `BMimeType::GetPreferredApp()`, `be_roster->Launch()` | none |
| Pictures | Translation Kit: `BTranslationUtils::GetBitmap()`, as ShowImage | none |
| PDF pages | none in R5 | **PDFium translator** (section 4) |
| Video and audio | Media Kit: `BMediaFile`, `BMediaTrack`; MediaPlayer's playback (`haiku/src/apps/mediaplayer`) | A small playback view. MediaPlayer's controller is app-internal, so the view uses `BMediaTrack` directly or Haiku's `BMediaPlayer`-like pieces. To check in step 0 |
| Text files | `BTextView` with the stxt translator | none |
| Documents as text | Writan's translators offer `B_STYLED_TEXT_FORMAT` (`distro/translators/README.R5.md`); `BTextView::SetStylable()` | none for the first version |
| Documents as pages | Writan's layout, inside Writan | **Later**: layout in a shared library (Writan round) |
| Pages and words line | `Document:Pages`, `Document:Words` attributes (Writan writes them, `docs/WRITAN.md`) | none |
| Picture size line | `Media:Width`, `Media:Height` attributes (Tracker writes them, `Thumbnails.cpp`) | none |
| Folder details | Section 2 | as section 2 |

## 2. Folder size

Haiku ticket mirror [#3185](https://github.com/r5-operating-system/r5os/issues/3185).

### What the person sees and does

- In list view the **Size** column shows folder sizes. A folder shows **…** in gray while it is counted, then its size. Sorting by Size sorts folders with the files.
- The count line at the bottom adds the size of the selection, folders included: **"2 of 11 items selected · 17.1 GB"**. With nothing selected it says "11 items", as now.
- Counting runs in the background at low priority and never blocks the window. The folders in view go first.
- A size stays known while Tracker runs. It is counted again when the folder changes (node monitor on that folder), when the window is opened again, and with **Recalculate folder size** (already in Get info's menu, now also in the File menu of a list view).
- On a network share and on a read-only CD, folder sizes are not counted (gray "–"). Get info still counts them when asked.
- Tracker settings, Windows: **Show folder sizes** (on by default).

### Where it lives

In Tracker. The count is `FSRecursiveCalcSize()`, which Get info already uses. A shared call is only worth it with a second user; none yet.

### Inventory

| Piece | Existing class or call | Gap |
|---|---|---|
| Count a folder | `FSRecursiveCalcSize()` (`FSUtils.cpp`), run by `BInfoWindow::CalcSize()` | Run it from a background queue for many folders, cancelable, lowest priority |
| Background queue | `BSupportKit::BPrivate::JobQueue`, as `Thumbnails.cpp` uses | none |
| The Size column for folders | `WidgetAttributeText` (`WidgetAttributeText.cpp`) draws "-" for folders today | Show the counted size, "…" while counting |
| Sort by size | `BPoseView` sort on the size column | Sort folders by the counted size |
| Selection total | `BCountView` (`distro/desktop/src/kits/tracker/CountView.cpp`) | Add the size text |
| Recount on change | Node monitor, already watched per window | Drop the cached size of a changed folder and the folders above it in view |
| Recalculate | `kRecalculateSize` in `InfoWindow` | Same command in the list view's File menu |
| Setting | `TrackerSettings`, `TrackerSettingsWindow` | One checkbox |
| Fail case | #4627 (fixed: a failed walk shows an error, not a partial size) | Keep that rule: a failed count shows "–", never a partial size |

## 3. File work

### 3a. A zip opens as a folder

- Double-click a **.zip**. A normal Tracker window opens with what is inside: icons, list view, thumbnails, quick preview, all as in any folder. The tab shows the zip's name. The count line at the bottom starts with a small zip mark and says **"read-only"**. The window decorator owns the tab, so Tracker can't put the mark there. This differs from question 3, which said "in the tab".
- Any program can open a file from it, and the file opens as it is (read-only).
- **Drag** files or folders out of the window to unpack them there. **File > Extract all…** asks where (a folder next to the zip is the default) and runs in the copy queue (3c).
- Dropping files **into** the zip window is refused, with a short alert: "A zip opens read-only. To change it, unpack it first." Writing into zips is a possible later round.
- Expander stays installed and is in **Open with**. Zip-O-Matic stays installed; making archives through the Archive Kit (a Compress item in Tracker) is a later round.
- Other archives (tar, 7z, rar) keep opening in Expander for now.

**Where it lives.** Two pieces, both R5 code, MIT.

- The **Archive Kit** (owner, 6 Dec 2026): `libr5archive.so`, header `R5Archive.h`, namespace `BArchiveKit`, described in `docs/LIBR5.md` and R5Book in the same change. Haiku has no shared way to read an archive (Expander runs `unzip`, `tar` and others as commands), and archivefs, Tracker's Extract all, Quick Preview, thumbnails, Expander and other programs all need one. The shape follows the Storage Kit: `BArchive` opens an archive and walks it like `BDirectory` (`GetNextEntry()`), `BArchiveEntry` gives the name, size and date like `BEntry` and reads the data as a `BDataIO`; `InitCheck()` and `status_t` throughout. Not "Archiver": Haiku's `BArchivable` and `BArchiver` store objects, which is something else. A shipped call does not change.
- **One add-on per format**, as the Translation Kit has a translator per picture format: the kit finds the readers in the add-on folders (`B_SYSTEM_ADDONS_DIRECTORY` and the user's, folder `ArchiveReaders`), the way `BTranslatorRoster` finds translators, and asks each one whether it reads a file. A program sees no difference between formats, and a new format is a new add-on, without a change to the kit or to Tracker. Step 6 ships the zip reader on miniz, which R5 already ships (`distro/third_party/miniz`, MIT). tar (with tar.gz, tar.xz, tar.bz2 and tar.zst), 7z, rar and cab come later as add-ons on libarchive (BSD-2-Clause, in HaikuPorts), one pull request per format after a license report (owner's choices 15 to 18); rar and cab are read only, and rar never uses the unrar code, whose license does not fit R5. An `.iso` is not an archive here: it mounts as a disk. A solid 7z or rar archive needs a temporary cache to open one file from the middle.
- **Packing** (owner, 6 Dec 2026): the add-on interface has reading and writing from the first version, so it does not change later. An add-on says per format whether it reads, writes or both. The zip add-on reads and writes (miniz writes zips); tar and 7z can do both through libarchive; rar only reads. `BArchiveKit` gets a writer class in the same Storage Kit shape (add an entry from a `BEntry` or a `BDataIO`). This is making a new archive; changing a zip in place is still a later round.
- **Settings, Archives** (owner, 6 Dec 2026): a page under System, an add-on in `add-ons/Settings` like every page, modelled on Haiku's DataTranslations, which lists the translators. One row per format the installed add-ons know: its name, Unpack and Pack (what the add-on can do), and an "Open as folder" check box, on for zip, that decides whether a double-click opens the archive as a folder or in its preferred program (Expander). A change is applied at once; Revert and Defaults as on every page; the page is not locked. Card and subtitle: "Archive formats you can open and create". The kit keeps the choice in `~/config/settings/r5/archives`, so Tracker and other programs read the same value through the kit.
- **Compression options** (owner, 6 Dec 2026): for a format the add-on can pack, the Archives page shows a compression level, Fast, Normal or Maximum, and for 7z also "Solid". The choice is stored in the same settings file. In the kit, the writer takes its options as a `BMessage`, the way a translator does (`BTranslator::MakeConfigurationView()` shows them, the message carries them); a program that passes no options gets the choice from Settings, so Tracker's Compress and every other program pack the same way without asking. An add-on lists which options it knows, so the page shows only what a format can do. Encryption (a password on the archive) is not in the first version.
- **archivefs**: a read-only file system as a userlandfs module (Haiku's own interface, not FUSE), a thin layer on the Archive Kit. It reads every format the add-ons read. Tracker mounts the zip when it is opened and shows the mount as the window. It unmounts when the last window and the last open file are closed. A zip mount gets no desktop icon and no Deskbar entry. Because it is a real file system, every program, the open panel and the terminal see the files without a copy.

| Piece | Existing class or call | Gap |
|---|---|---|
| Read zip entries | miniz (`distro/third_party/miniz`, used by the ODT and DOCX translators) | The zip reader add-on of the Archive Kit |
| One way to read archives for every program | none in Haiku (Expander runs commands) | **Archive Kit**, `libr5archive.so`, with reader add-ons found like translators (`BTranslatorRoster`) |
| A file system in user space | userlandfs (`haiku/src/add-ons/kernel/file_systems/userlandfs`), Haiku interface | **archivefs module** on the Archive Kit; userlandfs in the image (today only the NetFS package uses it; to check in step 0) |
| Mount and unmount | `fs_mount_volume()`, `fs_unmount_volume()` as the Mount menu uses | Mount on open, unmount when unused |
| Hide the volume | Tracker's desktop and Deskbar list mounted volumes | Skip volumes of type archivefs |

### Built so far

Step 6, 7 Dec 2026. As designed, with these choices made while building:

- **Mounting goes through the mount_server.** Tracker runs as the person and may not mount; `r5_archive_mount()` asks the mount_server through its admin port (`r5_admin_send()`), where the kernel names the person. The mount_server checks that the person may read the zip and mounts it under `/boot/system/var/r5-archives/<uid>-<n>` (a folder of the person's own, 0700). Tracker already hides volumes mounted under another volume, so there is no desktop icon; Deskbar has no list of volumes.
- **Never parsed as root.** The mount is `archivefs:<uid>`: the userlandfs server starts one server per instance name, and archivefs gives up uid 0 for the person's uid, gid and groups before it opens the zip.
- **Closed to others.** Everything in the volume is the person's: folders 0700, files 0600 (0700 when they run). The volume refuses every write; the write bit is there so that a copy dragged out can be changed. Someone else is refused by a path and by an `entry_ref`. The zip's name is the volume name, which `df` shows to others.
- **Entries that leave.** The Archive Kit gives out no entry with a leading `/` or a `..`, and no link to an absolute path or out of the archive, whatever the add-on says. The zip add-on unpacks no further than the size an entry declares.
- **Unmount.** Tracker releases the volume when the last window on it closes or moves away; the mount_server unmounts it within 3 seconds once no file in it is open, and also when Tracker has quit or crashed. While another person is shown, the hidden Tracker keeps its windows, so the mount stays (closed to others).
- **Double-click** matches the zip by its type, so an OpenDocument or Word file, which is a zip too, opens in its own program.
- **tar, 7z, rar and cab** (7 Dec 2026, #4973 to #4976, choices 15 to 17 and 19 to 22): four add-ons on libarchive in the package `archive_formats`, described in `docs/LIBR5.md`, "Archive Kit". archivefs needed no change. Tracker now also checks the contents before it mounts (a `.tar.gz` has the type of a plain `.gz`), shows the archive's own type icon in the count line, names the archive in the drop alert, and leaves the whole extension (".tar.gz") out of the Extract all name. A rules file in that package gives Expander `bsdtar` for the new formats and for rar, because R5 ships no unrar.
| Unpack by dragging out | Tracker's copy (`FSUtils.cpp`) | none: it is a copy from a read-only volume |
| Extract all | Copy of the whole mount into a new folder | A menu item |
| Zip mark | The tab belongs to the window decorator, which draws only the title | The mark sits in the count line: the zip type's mini icon (`r5_mime_icon_bitmap()`) before "read-only". The tab shows the name, "Photos 2025.zip" |
| Double-click opens the folder | The zip type's preferred app is Expander (`mime_db/application/zip`) | Tracker opens a zip as a folder before it looks at the preferred app, like a package file. Open with still lists Expander |

### A disk image (.iso) opens as a disk (#4977)

Owner's choices: 7 Dec 2026 (read-only, with the iso9660 and UDF drivers, as a real disk, the normal Unmount unregisters it) and 13 Dec 2026 (option A: like a USB stick of the person who opens it).

- A double-click already starts `mountvolume`, the preferred program of `application/x-cd-image`. For someone who is not root it now asks the mount_server (`kMountDiskImage`, admin port), which checks that the person may read the image, registers it, compares the registered disk with the image as the person reads it, and mounts the ISO 9660 or UDF volume read-only with `uid` and `gid`. It shows on the desktop like any disk and opens in Tracker.
- With those arguments, iso9660 and UDF (`fs/r5_fs_owner.h`) give every node to that person: read for the owner, execute only where the image marks it, nothing for the group or others, no setuid or setgid. The image's own owners and modes are not used, so an image someone made can't hand out root. Before, iso9660 and UDF checked no permissions at all.
- Unmount (Tracker, Deskbar) works through the usual owner check, and then the mount_server unregisters the image. Mount all, a restore and the Mount menu never mount an image of a person.
- When its owner logs out, the image is unmounted and unregistered (owner, 13 Dec 2026). During a switch it stays with its owner, like a stick.

| Piece | Existing class or call | Gap |
|---|---|---|
| Double-click | `mountvolume` is the preferred app of `application/x-cd-image` (Haiku) | For non-root: the mount_server request instead of registering itself |
| Register a file as a disk | `BDiskDeviceRoster::RegisterFileDevice()` (`diskimage`) | Needs uid 0 (`r5_may_change_disks()`): done by the mount_server |
| Who asks, may they read it | Admin port (`r5_admin_send()`), `check_readable()` of the archive mounts | none |
| Mount read-only as the person | `BPartition::Mount()` with `uid`/`gid`, as FAT for a stick | **iso9660 and UDF take `uid`/`gid`**, check permissions, drop setuid |
| Unmount | `kUnmountVolume`, `r5_check_volume_request()`: the volume root is the sender's | Unregister after the unmount |

### 3b. Renaming many files at once

- Select several files and press **F2** (or File > Rename). The name of the first one becomes editable, as for one file.
- What you type is used for all of them, with a number in the window's order: "Holiday" gives "Holiday 1.jpg" to "Holiday 8.jpg". Each file **keeps its own extension**.
- A **#** in the text sets where the number goes and how many digits it has: "IMG_###" gives IMG_001, IMG_002 and so on.
- While you type, the other selected files show their new names in italics, and a line under the field says "8 files: Holiday 1.jpg … Holiday 8.jpg · Enter renames, Esc cancels".
- **Enter** renames all of them. **Esc** changes nothing. If a new name already exists in the folder, Tracker skips the number that is taken and keeps counting: no question, nothing overwritten.
- **Edit > Undo** puts all of them back in **one** step.

**Where it lives.** In Tracker, in the in-place editor (`TextWidget.cpp`).

| Piece | Existing class or call | Gap |
|---|---|---|
| Edit a name in place | `BTextWidget::StartEdit()` / `StopEdit()` (`distro/desktop/src/kits/tracker/TextWidget.cpp`) | With more than one file selected: the pattern, the hint line, the italic new names |
| Rename one file | `BEntry::Rename()` through `ShouldEditRefName()` and `EditModelName()` | Loop over the selection |
| Name already exists | `FSMakeOriginalName()` style check (`FSUtils.cpp`) | Take the next free number instead |
| Undo | `RenameUndo` (`FSUndoRedo.cpp`), one item per file | **One undo item for many renames** |
| Window order | `BPoseView` pose list, as shown | none |

### 3c. One copy queue and one conflict question

**Queue.**
- Every copy, move, extract and empty-trash job shows in the one **Tracker status** window, as today.
- Jobs that read from or write to the same disk run **one at a time**, in the order they were started. A job to or from another disk starts at once.
- A waiting job shows an empty bar and **"Waiting for 'Moving 4 items' (same disk)"**. Its buttons are **↑** (move to the front: it runs next) and **■** (remove it). A running job keeps **Pause** and **Stop**.
- The bar line shows what is done, the speed and, after a few seconds, the time left.

**Conflict question.** When a file being copied or moved already exists:
- An alert in Haiku's shape (icon stripe at the left) says **"'Lake.jpg' is already in Pictures."**
- It shows both files with a thumbnail (or icon), size and date, and marks the newer one with a **Newer** label.
- Buttons: **Stop** at the left; **Skip**, **Keep both**, **Replace** at the right. Keep both is the default (Enter), so Enter never loses a file (review #4931, A2, 6 Dec 2026).
- **Do the same for the other 12 files** appears only when more conflicts are coming, with the real number of files that clash with a file (merged folders are not counted), and is off by default. A "for all" answer at the top does not reach the files inside merged folders; those ask on their own (review #4931, A2).
- **Keep both** gives the new file the name "Lake copy.jpg" (then "Lake copy 2.jpg"), as Duplicate does.
- **Esc** is Stop: what is already copied stays, and nothing else is done.
- Folders are merged without a question. Only files ask. The existing refusals stay: a file can't replace a folder, a folder can't go into itself, and the system folder warnings stay.

**Where it lives.** In Tracker (`FSUtils.cpp`, `StatusWindow.cpp`). The queue knows a disk by `dev_t`.

| Piece | Existing class or call | Gap |
|---|---|---|
| Status window, pause, stop | `BStatusWindow`, `BStatusView`, `CheckCanceledOrPaused()` (`distro/desktop/src/kits/tracker/StatusWindow.cpp`) | A "Waiting" state, ↑ to the front, the time left |
| Running jobs | Each job is its own thread (`MoveTask` in `FSUtils.cpp`), all at once | **A queue per disk** (`dev_t` of source and target): a job waits while another job uses the same disk |
| The question | `BAlert` with Skip, Skip all, Replace, Replace all, Cancel (`FSUtils.cpp`, the R5 snippet adds Cancel) | Replace by a small alert window with the two files, three buttons and the checkbox. `BAlert` cannot hold the thumbnails and the checkbox |
| "name copy" | `FSMakeOriginalName()` (`FSUtils.cpp`), as Duplicate | none |
| Thumbnails in the question | Section 4 (`r5_file_thumbnail_bitmap()`) | as section 4 |
| Newer | `BStatable::GetModificationTime()` | none |

## 4. More thumbnails

### What the person sees

- **PDF**: the first page, with the red PDF label.
- **Writan documents, DOCX, ODT**: the first page, with their label. A file saved by Writan already carries it. A file from elsewhere uses the picture LibreOffice or Word put inside it (ODT always has one; DOCX sometimes does). Without one, it keeps its icon until Writan saves it.
- **Video**: a frame a little way in (10 %, at most 30 seconds in), with a film edge at the left and the length at the lower right ("2:14").
- **Pictures**: as now.
- On **BFS** the thumbnail is kept in the file (`Media:Thumbnail`), as Haiku does. On **NTFS, FAT and exFAT** it goes to a cache in the home folder (`~/config/cache/thumbnails`), kept by path, size and date, and pruned when it passes 512 MB. On **network shares** no thumbnails are made, so folders open fast.
- The Tracker setting **"Show thumbnails"** (today "Generate image thumbnails") covers all kinds.

### Where it lives

- Making thumbnails moves out of Tracker into a small background helper, **thumbnailer** (`application/x-vnd.R5-Thumbnailer`), started by Tracker when there is work. A broken video or PDF can then crash only the helper. The helper writes the attribute or the cache file. On BFS, Tracker's node monitor already picks up the new attribute (`Thumbnails.cpp`). For the cache, the helper messages Tracker.
- Everything that turns a file into a picture goes through the **Translation Kit** (`B_TRANSLATOR_BITMAP`), the Haiku way. ShowImage and every other program get PDF pages and document previews for free:
  - **PDF translator** on PDFium (BSD-3-Clause, Google). Translator code R5, MIT. Added 7 Dec 2026 after the license report (`docs/PDFIUM-LICENSE-REPORT.md`): `distro/icons/pdf`, PDFium from `distro/pdfium`. The first page by default; another page through `B_TRANSLATOR_EXT_DOCUMENT_INDEX`, as Haiku's TIFF translator.
  - The **ODT and DOCX translators** also offer `B_TRANSLATOR_BITMAP` from the picture inside the file (miniz, already linked).
  - **Video**: a translator that gives one frame through the Media Kit (`BMediaFile`, `BMediaTrack::SeekToTime()`, `ReadFrames()`).
- A shared call so other programs show the same pictures: **`r5_file_thumbnail_bitmap(path, side)`** in `libr5icons` (`R5Icons.h`). It returns the thumbnail from the attribute or the cache, or `NULL` when there is none, so the caller shows the icon (changed 4 Dec 2026 while building: Tracker must tell the two apart). It never makes one. Users: Tracker's conflict question, Quick Preview, the open and save panels, Appsolutely. Added at the end, described in `docs/ICONS.md` and `docs/LIBR5.md` in the same change.

### Inventory

| Piece | Existing class or call | Gap |
|---|---|---|
| Make, scale, store as WebP 128 | `GenerateThumbnailJob` (`haiku/src/kits/tracker/Thumbnails.cpp`): Translation Kit, `ScaleBitmap()`, `Media:Thumbnail`, `Media:Thumbnail:CreationTime` | Run it in the helper; not only `image/*` (`ShouldGenerateThumbnail()`) |
| Read and show | `GetThumbnailFromAttr()`, `IconCache` | Also read the cache for non-BFS disks |
| Refresh in every window | R5 fix #4628 (thumbnail reaches every open window) | none |
| Delete with the file | Open: [#3214](https://github.com/r5-operating-system/r5os/issues/3214) (cache entry stays) | Prune the cache too |
| Pictures | Translation Kit image translators | none |
| PDF | none (PDF Writer in `distro/print` only writes) | **PDFium translator** |
| Writan documents | Writan writes `Media:Thumbnail` on save (`docs/WRITAN.md`) | none |
| DOCX/ODT from elsewhere | ODT/DOCX translators (`distro/translators`) on miniz | Offer the embedded picture as a bitmap |
| Video | Media Kit; no frame grabber in Haiku | **Video frame translator** |
| Non-BFS disks | Haiku writes nothing there ([#2965](https://github.com/r5-operating-system/r5os/issues/2965)) | **The cache** |
| Network share check | `BVolume::IsRemovable()`, `fs_info` (`fsh_name`: `smbfs`, `nfs4`, `netfs`) | Skip remote volumes |
| Label on a thumbnail | Document icon labels (`docs/ICONS.md`) | Draw the format label on document thumbnails |
| Shared call | `r5_file_icon_bitmap()` (libr5icons) | **`r5_file_thumbnail_bitmap()`** |

## Order of work

Each step is its own PR. The order lets the shared pieces land first.

1. **Thumbnails**: the helper, the cache, `r5_file_thumbnail_bitmap()`, the video frame translator, the ODT/DOCX embedded picture. Then the PDFium translator, after its license report.
2. **Folder size**.
3. **Copy queue and conflict question** (uses step 1 for the thumbnails in the question).
4. **Rename many**.
5. **Quick Preview** (uses steps 1 and 2).
6. **Zip as a folder**: the Archive Kit with the zip add-on (reads and writes), then archivefs, Tracker and the Settings page Archives (step 0 checks userlandfs in the image).

Each step: jam only; QEMU screenshots only where the owner asks (UI work). The zip file system is the one kernel-adjacent piece: a short QEMU boot to mount and read a zip.

## Open, for later rounds

- Real pages in Quick Preview and thumbnails for documents never saved by Writan need Writan's layout in a shared library.
- Writing into a zip.
- More formats as folders (owner, 7 Dec 2026): built, see 3a, "Built so far" (#4973 to #4976). 7z can only be written solid with libarchive.
- A single compressed file without tar (`.gz`, `.xz`, `.bz2`, `.zst`) is not part of this round.
- `.iso` (#4977): a double-click mounts the image read-only as a real disk, with the iso9660 and UDF driver R5 already has, not through the Archive Kit.
- Writan's own type (`.r5doc`) has no label colour yet; that belongs to the Writan icon work.
