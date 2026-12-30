<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# File types: an account keeps only its own changes

Status: the owner said yes on 23 Dec 2026 and **built** (#5806). In QEMU all 89 checks passed (`CHANGELOG.md`, 23 Dec 2026). The text below is the design, corrected where the code differs, and after the two reviews of the same day.

Everything below comes from reading the code at `d0c2dfeca7`. What was not looked at is marked **not yet investigated**.

## Short version

- Today the first change to a file type copies the whole type into the account. From then on the copy hides the system's type: its icon, name, extensions, everything.
- Proposal: the account stores only the values that were changed there, in a new folder, `~/config/settings/mime_db_changes`. Every other value is read from the system.
- A removed value gets a small marker, so "removed" and "never changed" are no longer the same thing.
- An existing account is converted once, at sign-in. The old folder `~/config/settings/mime_db` is only read and stays as it is. It is the backup, and an older R5 started from the boot menu still uses it.
- The comparison at every sign-in goes away. New icons are visible as soon as the system has them, and #5777 can no longer arise.

## How it works today

`DatabaseLocation` (`distro/user-paths/storage/mime/DatabaseLocation.cpp`) has a list of folders, set up in `database_support.cpp` (`kBaseDirectoryConstants`):

| Place | Folder | Whose |
|---|---|---|
| 0 | `~/config/settings/mime_db` | the account, the only one that is written |
| 1 | `~/config/non-packaged/data/mime_db` | the account |
| 2 | `~/config/data/mime_db` | packages in the home |
| 3 | `/boot/system/non-packaged/data/mime_db` | the system |
| 4 | `/boot/system/data/mime_db` | the system's packages |

- **Reading:** `_OpenType()` (line 788) takes the first folder that has the type, and every value comes from that one file.
- **Writing:** `OpenWritableType()` (line 109) copies the type to place 0 first (`_CopyTypeNode()`, line 886).

**It is mostly programs that cause the copies.** Every program that starts calls `create_app_meta_mime()` for itself (`distro/desktop/src/kits/app/Application.cpp:537`), which fills in what its type lacks. With an empty database, one sign-in made 83 copies (measured in QEMU, `CHANGELOG.md`, 23 Dec 2026).

**What a delete does today depends on chance.**
- `DeleteAttribute()` (line 349) removes a value only when the account happens to have a copy. Without one it returns "not found", and `Database.cpp` turns that into success (for example `DeleteIcon()`), so nothing happens.
- `Database::Delete()` removes the account's file. For a type of the system that means "back to the system's". It has never been possible to hide a type of the system.

## The approaches

| | A. Small files in the same folder | B. Small files in a new folder | C. Keep the copies, improve the refresh |
|---|---|---|---|
| What changes | Reading per value; the full copies are cut down in place | Reading per value; the changes go to `mime_db_changes` | The Storage Kit records the hashes of what it copied; Login uses those |
| New icon visible | At once | At once | At the next sign-in |
| "Removed" is known | Yes, marker | Yes, marker | No, still depends on whether a copy exists |
| An older R5 on the same home | Sees half types: no icon, no extensions. Its own refresh then takes the missing values for removed ones | Finds its old folder as it left it | No difference |
| Conversion cut short | Old and new files are mixed in one folder | The old folder is complete; it is done again | No conversion |
| Work at every sign-in, as uid 0 | None after the conversion | None after the conversion | Stays, for every account |
| #5777 | Gone | Gone | Fixed for new copies |
| Size | Large | Large, slightly more than A | Small |

**Recommendation: B.** C treats the result and not the cause: 83 copies per account stay, and so does the comparison by uid 0 at every sign-in. A and B are the same for the person, but B is the only one that never writes in the old data. That matters because "R5 Operating System, previous state…" is an entry of R5's own boot menu (`docs/design/INSTALL-UPDATE.md`), and it starts an older Storage Kit on the same home.

## 1. Reading and writing per value

### The rule

For one value of one type:

1. The account's own file has the value, and it is not empty: use it.
2. The account's own file has the marker "removed" for it: there is no such value.
3. Otherwise: the first of places 1 to 4 that has the type, as today.

Places 1 to 4 are **not** mixed with each other. A package's file is a complete type in Haiku, and it keeps hiding the ones below it. Only the account's own changes are laid over it.

An empty value counts as absent. A write empties an attribute first, so an empty one is what a full disk or a power cut left. `MimeDatabaseRefresh.cpp:509` already treats it that way.

### What an own file contains

- `META:TYPE`, always. All code that lists types recognises a file by it (`DatabaseDirectory.cpp`, `InstalledTypes.cpp:433`, `SupportingApps.cpp:302`), so that code stays as it is. It is written first: a file with only `META:TYPE` says nothing and does no harm.
- The changed values, under their normal names.
- Markers (section 2).
- `R5:changes`, when the type came from another place at the time the file was made. When the package with that type goes, and the file has nothing but the app hint (`META:PPATH`, which the first start of a program writes) and markers, the type is not installed any more: not for `IsInstalled()`, not in the registrar's lists, and `Install()` makes it anew. A value the person changed keeps the type. A type the account made itself does not have the attribute, so one with only a name stays installed.

A type that exists only in the account (made by the person, or of a program in the home) has all its values there, as today.

### Reading next to a writer

A write empties the attribute first, and a value that is set back to the system's is removed. A reader can look just before that. When the own file has an empty value, the reader waits 1 ms and looks again; when the own value is gone or cut off at the moment of reading, it looks the value up again. Three times at most. A value left empty by a full disk costs those 3 ms at each read.

### Writing

- No copy is made any more.
- **A value equal to the system's is not stored.** The own value and the marker are removed, and the type follows the system again. Without this rule `mimeset -f`, which sets every value of a program again, would bring the full copies back. Consequence: somebody who deliberately picks the program that is already the default moves along when R5 changes that default. Today's refresh has the same result.
- Lists (extensions, columns in Tracker, supported types) are flattened messages. They are compared by content (`BMessage::HasSameData()`), without `what` and the field `type` that `GetFileExtensions()` adds.
- A list is one value. Somebody who adds one extension keeps their own list, and does not get an extension R5 adds to that type later. The same as today. Storing "plus this one, minus that one" is possible later and is not part of this.

### Only for accounts

This is a switch on `DatabaseLocation`, set by `default_database_location()` and `fill_user_database_location()`. A `DatabaseLocation` filled with `AddDirectory()` alone works as today. That is needed: jam makes the types of every program with `mimeset --mimedb <new> --mimedb <system>` (`BeOSRules`, `CreateAppMimeDBEntries1`), and those files go into packages and must be complete.

### Every reader and writer

| Code | Today | What changes |
|---|---|---|
| `DatabaseLocation`: `ReadAttribute()`, `ReadMessageAttribute()`, `ReadStringAttribute()` | One node from `OpenType()` | Reads per value. Description, extensions, preferred app, rule, app hint, columns and supported types all go through these three |
| `DatabaseLocation::GetIconForType()`, both | One node | Per value. The bitmap version gives one node to `BIconUtils::GetIcon()`; the vector icon and the two bitmaps can now come from different files. The order stays: vector first for 32-bit bitmaps, old bitmap first for `B_CMAP8`. One exception: when the account has a vector icon of its own, the system's bitmap is not used, because it belongs to the icon that was replaced |
| `DatabaseLocation::OpenWritableType()`, `WriteAttribute()`, `DeleteAttribute()` | Copy, then write | No copy; the two rules above |
| `Database.cpp:466` and `:527` (`SetIconForType()`) | Opens the node and writes itself | Uses `WriteAttribute()` |
| `Database.cpp:129` (`Install()`) | Copies a system type | Section 5 |
| `Database.cpp:204` (`_SetStringValue()`) | Skips an unchanged value, but compares the length without the final zero with the length including it, so it never matches a value it wrote itself | Not needed any more: `WriteAttribute()` compares. Left alone, so the notices stay the same |
| `AppMetaMimeCreator.cpp:87` | Opens one node and asks it which values exist. The only caller of `OpenType()` outside `DatabaseLocation` | Asks per value (new `HaveAttribute()`), or it would write everything the small file lacks |
| `AppMetaMimeCreator.cpp`, mini and large icon | Makes bitmaps from the program's vector icon and stores them | For an account: not when the program has a vector icon. Those bitmaps go stale; without them `GetIcon()` makes them from the vector icon |
| Sniffer: `SnifferRules.cpp:564`, `AssociatedTypes.cpp:429`, `TextSnifferAddon.cpp` | Through `DatabaseLocation` | Nothing |
| `InstalledTypes.cpp`, `SupportingApps.cpp` | List the folders through `DatabaseDirectory`; read only `META:TYPE` themselves | Nothing |
| `DatabaseDirectory` | Merges the folders | Leaves out what a removed package left (`R5:changes`, above) |
| `libbe`, `BMimeType` | All getters through `default_database_location()`; changes through `MimeRequest.cpp`, in the program itself | Nothing in `MimeType.cpp` |
| `libbe`, `BRoster` (`Roster.cpp:2012`, `:2163`, `:2517`) | Sets and removes app hints | Nothing. It now stores a hint of one line, not a whole type |
| Registrar, `MIMEManager.cpp` | `fill_user_database_location()` per account, read only | Only the folder name in `database_support.cpp` |
| `mimeset`, `setmime` | Through `libbe`, or an own `DatabaseLocation` | Nothing |
| Tracker, `InitMimeTypes()` (`TrackerInitialState.cpp`) | Through `BMimeType` | See below |
| `distro/settings/FileTypesModule.cpp:371` to `:460` | Opens the files itself, to know whether Defaults has something to do | Asks `DatabaseLocation` whether the account has own values for the fields it shows. `libbe` does not export that class, so the page links `libstorage_kit_mime.a`, as the registrar and `mimeset` do |
| The separate FileTypes program | Through `BMimeType` | Nothing |
| `distro/users/MimeDatabaseRefresh.cpp` | Opens the files itself | Section 4 |
| `scripts/mime-notices-5350-guest.sh:96`, `scripts/tracker-extensions-guest.sh:45` | Read `settings/mime_db` | The new folder |

Programs outside this repository that open `settings/mime_db` themselves: **not yet investigated**. In this repository there are no others.

### Tracker writes types that are not complete

`InitMimeTypes()` runs at every start of Tracker and fills in what a type lacks. Three types lack something in the system, so Tracker writes them into every account, and those values would hide the system's for ever:

- **Query template** (`application/x-vnd.be-querytemplate`) has no long description. Tracker therefore sets the whole type again at each start, with the name "Be Query template" where the system says "Query template". Its long description is an empty text, which `SetLongDescription()` handles as a delete, so it is never satisfied.
- **Person and print job** have no columns for Tracker (`META:ATTR_INFO`). Printer has none either, but Tracker sets those only when it is built for BeOS Dano, so nothing is written for it.

These values belong in `distro/mime_db`, as was done for four icons in #5783. `scripts/generate-tracker-type-files.py` already writes the one of the print job.

## 2. Deleting

| What happens | What the account stores |
|---|---|
| Nothing changed | Nothing |
| A value the system also has is removed | The marker. For `META:ICON` it is an attribute `GONE:ICON`: `META:` becomes `GONE:` |
| A value only the account has is removed | Nothing: the value goes |
| The value is set again | The value; the marker goes |
| A type the person made is deleted | The file goes, and the type is gone |
| A type of the system is "deleted" | The file goes, with all changes and markers: the type is the system's again. As today and as in Haiku; Defaults on the File types page works this way |

- One attribute per marker, not one list. Programs change the database without a lock between them, and a list would lose a marker when two of them write.
- The marker has the same length as the name it replaces, so a long name (`META:ICON:` with a type behind it) always fits.
- When both exist, the value wins. A write stores the value first and then removes the marker; a delete stores the marker first and then removes the value. A reader in between sees the old or the new state, never a third one.

**The Delete button in Settings.** On the File types page, Delete is enabled for every type (`FileTypesModule.cpp:1233`). For a type of the system it either brings the system's version back or, without a copy, shows "Couldn't delete this file type." With no accidental copies left, that error would show much more often. Proposal: Delete is disabled for a type that comes with R5 or a package. Defaults is the button for that.

## 3. Existing accounts

Login converts at sign-in, before the desktop starts, where it calls `refresh_user_mime_db()` now (`AccountAdmin.cpp:700`). It reads the old folder, the hashes in `mime_db_base` and the system's types, and writes only in the new folder.

| The account's old value | Result |
|---|---|
| Equal to the system's now | Not stored |
| Empty, or one of the known Tracker icons (`kTrackerIcons`) | Not stored |
| Equal to the base, the system has something newer | Not stored: the new one shows |
| Differs from both, or there is no base for it | **Stored as the account's choice** |
| Missing, the base had it, the system has it | Marker "removed", but not when nothing changed the file after it was made (a copy that a full disk cut short), and not for the app hint, the list of supported types and bitmaps next to a vector icon, which go without the person |
| Missing, not in the base | Not stored |
| Old bitmaps of a program's own type, next to a vector icon | Not stored |
| A type the system does not have, equal to the base | Not stored: the program is gone |
| Any other type the system does not have | Stored completely |

These are the decisions of the refresh that was tested over six starts, except the bitmaps and an account without a base.

**An account without a base.** Every account from before 23 Dec has none, those of Alpha 1 included. `BaseMaker` makes one in memory: a type of the first copy that nothing wrote to later counts as unchanged. The refresh also counted every value of an application's own type as unchanged, and so dropped an icon or a name that the person had given an application. Now only these count as unchanged there:

- what no person sets: the supported types, the icons for files of other types, and the app hint;
- an icon that R5 shipped. `distro/users/ShippedIcons.h` has the hash of the own icon of every application in the history of the repository up to #5779, with that application's signature. The other pictures in a program, such as folders and flags, are not in it, and an icon of one application does not count for another. `scripts/generate-shipped-icons.py` writes it. The list is complete, because no account without a base was made after that.

**When in doubt, a value is kept.** So an old icon of an application that does not come from this repository, and an old name, stay until Defaults is clicked.

**Once, per type, and safe to interrupt.** First Login finds out which types have something to go over and puts a mark for each on the new folder (`R5:todo:<type>`), and then `R5:converted`. Only then the first type goes over. A type goes over as a whole or not at all, and its mark goes when it is on the disk. The next sign-in does only the types that still have a mark. So what the person did since with the other types, such as Defaults, stays. A value that is already in the new folder is newer and is not overwritten.

**A power cut.** BFS logs the size of a larger attribute, but not its contents. So Login first puts a mark for each value on the file (`R5:new:<name>`), then the value, and takes the marks away after a `sync()`. A value that still has its mark at the next sign-in is removed and written again. When a program changes or removes the value in the meantime, the Storage Kit takes the mark away, so a newer choice stays.

**An account that was put back by a tool.** `BaseMaker` looks at when a file was made and when it was last changed. A tool can lose those times, and then the whole account looks unchanged. So they do not count when no type at all was changed after it was made (the first start of any program does that), and not for a file that is older than its own creation. What differs is kept then, old values of the system too. Not covered: a tool that restores no time at all, when programs were started between that and the first sign-in with this change.

**One conversion at a time.** Login has one instance, and prepares a home under its looper lock. The one exception is the move of an old disk's home on a thread of its own (`move_first_home()`); until that has written "done", which is after the conversion, Login answers a sign-in of the same account with "busy".

**When something fails** it holds for that type alone: a value that cannot be read or written, in the account or in the system, or a type of more than 4 MB. It is logged, keeps its mark, and shows the system's values until then. The choices are still in the old folder. After 64 MB in one sign-in the types that are left keep their mark too. Nothing is converted or marked when a whole folder cannot be read, or, for an account without a base, one of the two folder types that tell what kind of account it is.

**What is left out for good, with a line in the log:** a type that is a link, belongs to another account, has a second name, or has a name longer than a MIME type can be.

**An old folder that is a link,** or not a folder, is not a new account: it is logged, nothing is marked, and the next sign-in looks again.

**A new account** has no old folder (only `ENOENT` counts as that) and is marked at once. **Root** (`/boot/system/var/root`) starts empty: only programs write there, and they fill it in again.

**The old folder stays.** Removing it is a later decision, after a release or two.

**An older R5 on the same home:** it uses the old folder and its own base, and works as before. It does not see changes made in the newer R5. The other way round, a change made in the older R5 after the conversion is not taken over. Taking those over would mean comparing at every sign-in again; I advise against it.

**Haiku on the same home:** Haiku reads `settings/mime_db` too, so it is in the same position as an older R5. Not tested.

**A program that runs before the first sign-in** (over SSH, for example) sees only the system's types until the account has signed in once.

## 4. What remains of the refresh, and #5777

- The part that compares and rewrites at every sign-in goes: `Refresher`, writing the base, removing types.
- Reading the databases safely, `BaseMaker` and the hashes stay, for the conversion. They can go when no R5 from before this change is updated any more.
- **#5777 disappears**, because nothing is copied. One rest: an account in which it already happened carries that one old value along as if it were a choice. Defaults on the File types page clears it. Nothing on the disk tells the two apart.

## 5. Compatibility

No function, class or field of the public API changes. `DatabaseLocation` is a private class. `libbe`, the registrar and `mimeset` each link it from `libstorage_kit_mime.a` and are built together. Its existing functions still keep their names and arguments, and new ones are added.

| Different result | Right? |
|---|---|
| A program sees the system's new icon, name or extensions although something else of that type was changed | Yes, this is the purpose |
| `SetIcon(NULL)`, `SetPreferredApp(NULL)` and so on work on a type of the system that the account had not changed. Today they return `B_OK` and do nothing | Yes, it is what the call promises |
| `BMimeType::Delete()` on a system type without own changes returns `B_ENTRY_NOT_FOUND` more often, as there are fewer copies | Yes, the same answer as today without a copy |
| The first change to a system type sends the notice for that change (icon, preferred app, …), not "type created" | Yes, the type already existed |
| `BMimeType::Install()` on a system type returns `B_OK` every time and writes nothing. Today: `B_OK` first, `B_FILE_EXISTS` after that | Yes. A new type still gives `B_OK`, then `B_FILE_EXISTS` |
| After a package is removed, a type the person had changed keeps only the changed values. Today the old copy keeps the package's icon and name too | Yes, those were the package's |
| After a package is removed, a type that only had an app hint is not installed any more | Yes, the person never made it |
| A program or script that reads the files in `settings/mime_db` sees the state of the conversion | It has to use `BMimeType`. To be written in R5Book, "Porting to multi-user R5" |

## 6. Speed

- **A type without own changes:** the same work as today, for an account without a copy of it. The folders are tried in order, up to five.
- **A type with own changes:** for a value that is not in the own file, the own file and then up to four more places.
- **An account with a full copy** finds everything at the first try today. After the conversion it does the same work as a new account.

Where it can matter:

1. **Recognising files.** Each request in a program makes its own `Database` (`MimeRequest.cpp`, `B_REG_MIME_SNIFF` and `run_update()`), and that one reads the rule of every type again. Haiku has 178 type files, and the types of the programs come on top. A folder of files without a type does this once per file.
2. **The registrar** forgets what it kept for an account after every change (`_Refresh()`) and reads it again at the next question.
3. **Tracker's icons:** it keeps them per type, so only the first time.

To measure in QEMU, on the build before and the build after, with a new account and with a converted one, five times each:

- `mimeset -F` on a folder with 500 files without a type;
- 200 calls of `BMimeType::GuessMimeType(ref)` in a small test program;
- the first `GetInstalledTypes()` after a change;
- the time from the password to the desktop. The refresh goes, so that should become shorter; how long it takes now was never measured.

Limit: not more than 10 % slower than a new account today. If a converted account fails that, the remedy is to keep the rule list between requests, not to go back to full copies. No such cache before a measurement asks for it.

## 7. Security

- **The registrar** (uid 0) reads an account's folder. Every node is opened through one function that calls `IsAcceptedNode()`: a regular file or folder, owned by the account or on packagefs. That holds for the own file and for the ones below it. A marker in a file that is not accepted does not count.
- `fill_user_database_location()` checks the new folder with `real_directory()` and the account's uid, as it does the old one.
- **The person's programs** write with the person's own rights. The registrar still never writes in an account.
- **Login** (uid 0) converts with the calls the refresh uses: `r5_admin_open_nofollow()`, no links, no files with a second hard link, only files of the account, the limits on size and number. A new file is made with `O_CREAT | O_EXCL | O_NOFOLLOW` and given to the account through the descriptor, so uid 0 only gives away what this call made. A file that is there already must be a regular one of the account without a second name. One of uid 0 is what a power cut left between making it and giving it away: its name is removed and it is made again. A folder of uid 0 is only given away when it is empty, and one of another account is refused; that holds for the new folder itself too. Login compares values by their bytes and never unflattens a message from a home.
- It becomes stricter: after the conversion uid 0 writes nothing in this folder any more, and it did at every sign-in.

## The work

**PR 1, the packages (#5782).** Small, separate, see below.

**PR 2, own changes only.** One pull request, because the Storage Kit and the conversion must arrive together: without the conversion every account would seem to lose its choices. In four commits:

1. Storage Kit: `DatabaseLocation`, `database_support.cpp`, and Haiku's `Database.cpp` and `AppMetaMimeCreator.cpp` copied into `distro/user-paths/storage/mime` and added to `scripts/apply-user-paths.py`.
2. Login: the conversion in place of the refresh.
3. Settings: Defaults and Delete on the File types page.
4. The three incomplete types; `docs/MULTIUSER.md`, `docs/ICONS.md`, R5Book, `CHANGELOG.md`; the two guest scripts.

Rough size: 500 to 700 changed lines, without the two copied files and the tests. It touches `libbe`, so every program uses it: two independent reviews before the build.

### Tests

A guest script with a small test program, for the rules: read, write, equal to the system, remove, set again, delete, lists, icons (vector and both bitmaps, and which one comes back), supertypes, notices, sniffer rule, attribute info, app hint, the registrar's lists, a type made by the person, a type whose package goes, two programs writing at the same time with a reader next to them. `scripts/mime-own-changes-guest.sh` also does the conversion over four starts: a type that fails, Defaults on another one, the next sign-in, and an old folder that is a link. Haiku has `MimeTypeTest.cpp`; whether it builds in R5 is **not yet investigated**.

In QEMU, one disk over several starts:

| Start | What | Expected |
|---|---|---|
| 1. The image before this change | Account A with full copies: a preferred app, a name, a removed icon, an own type, an added extension, an own icon. Account B new | |
| 2. The new image | Sign in with A and B | All six choices of A are there; every other value is the system's; the old folder is unchanged, byte for byte |
| 2, same session | Install a package that changes a type; remove a package | Visible at once, without signing in again |
| 3. Again | Sign in, start all programs | No type has a value that equals the system's; Tracker added nothing to its own types |
| 4. "Previous state…" | Sign in with A | Works with the old folder |
| 5. The new state again | Sign in with A | The choices are still there |

Separately:

- a reset of the virtual machine during the conversion, and a full disk;
- the steps of #5777;
- a link in place of the new folder, and of one type in it: the registrar must not follow it;
- fast user switching between A and B;
- the four measurements of section 6.

## Packages look like plain files (#5782)

**Cause.** The image build copies the packages without a type.

- `build_haiku_image` copies them with `$cp`, and nothing in the script or in the jam rules for images sets a type on them.
- Tracker looks at the contents of a file only on a volume that cannot store types (`Model::SniffMimeIfNeeded()`, `Model.cpp:1379`, the test `!volume.KnowsMime()`). R5's disk can store them, so a file without a type stays "Generic file".

**How Haiku does it.** The same script and the same rules, so a Haiku image should show the same; not checked on a running Haiku. A package that Haiku downloads itself does get its type, from `FetchFileJob.cpp:98`. So in Haiku the one who writes the package also writes the type.

**Proposal: the image build writes the type.** Tracker should not look at the contents:

- it would read every file without a type in every folder that is opened, also on slow disks and network disks;
- Haiku made the choice not to, for volumes that store types;
- other programs that read the type would still not see it.

**The fix.** `build_haiku_image` is copied into `distro/rest/build/scripts`, next to `build_haiku_package`, which is there already. Before a package is copied into the image it gets its type on the build machine:

	$addattr -t mime BEOS:TYPE application/x-vnd.haiku-package "$package"

This goes in two places: a loop over `$systemPackages` and `$otherPackages` before "Populating image", and the loop that adds the dependencies. `$addattr` is already a variable of this script. The FS shell's `cp` copies attributes unless told otherwise (`command_cp.cpp:46`). The contents of the package, and so its checksum, do not change.

`r5_late_image` cannot do it: the dependencies are copied after it runs, and I found no command in the FS shell that sets an attribute.

**Test.** In a new image, `catattr BEOS:TYPE` on every file in `/boot/system/packages`; the icon in Tracker, there and for a copy in the home; the same after an installation, as the installer copies attributes (`CopyEngine.cpp:451`).

**Limit.** An installed R5 keeps its plain packages until an update replaces them, because downloaded packages do have the type. I would not add code to repair the old ones.

## For the owner to decide

1. Approach B, with the conversion at the first sign-in and the old folder kept as a backup.
2. Included in that yes: Delete on the File types page is disabled for types that come with R5 or a package.
