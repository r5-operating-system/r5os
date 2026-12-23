<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# File types: an account keeps only its own changes

Status: the owner said yes on 23 Dec 2026 and the code is written. Not built and not run yet. The text below is the design, corrected where the code differs.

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

A type that exists only in the account (made by the person, or of a program in the home) has all its values there, as today.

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
| `DatabaseLocation::GetIconForType()`, both | One node | Per value. The bitmap version gives one node to `BIconUtils::GetIcon()`; the vector icon and the two bitmaps can now come from different files. The order stays: vector first for 32-bit bitmaps, old bitmap first for `B_CMAP8` |
| `DatabaseLocation::OpenWritableType()`, `WriteAttribute()`, `DeleteAttribute()` | Copy, then write | No copy; the two rules above |
| `Database.cpp:466` and `:527` (`SetIconForType()`) | Opens the node and writes itself | Uses `WriteAttribute()` |
| `Database.cpp:129` (`Install()`) | Copies a system type | Section 5 |
| `Database.cpp:204` (`_SetStringValue()`) | Skips an unchanged value, but compares the length without the final zero with the length including it, so it never matches a value it wrote itself | Not needed any more: `WriteAttribute()` compares. Left alone, so the notices stay the same |
| `AppMetaMimeCreator.cpp:87` | Opens one node and asks it which values exist. The only caller of `OpenType()` outside `DatabaseLocation` | Asks per value (new `HaveAttribute()`), or it would write everything the small file lacks |
| `AppMetaMimeCreator.cpp`, mini and large icon | Makes bitmaps from the program's vector icon and stores them | For an account: not when the program has a vector icon. Those bitmaps go stale; without them `GetIcon()` makes them from the vector icon |
| Sniffer: `SnifferRules.cpp:564`, `AssociatedTypes.cpp:429`, `TextSnifferAddon.cpp` | Through `DatabaseLocation` | Nothing |
| `InstalledTypes.cpp`, `SupportingApps.cpp`, `DatabaseDirectory.cpp` | List the folders; read only `META:TYPE` themselves | Nothing |
| `libbe`, `BMimeType` | All getters through `default_database_location()`; changes through `MimeRequest.cpp`, in the program itself | Nothing in `MimeType.cpp` |
| `libbe`, `BRoster` (`Roster.cpp:2012`, `:2163`, `:2517`) | Sets and removes app hints | Nothing. It now stores a hint of one line, not a whole type |
| Registrar, `MIMEManager.cpp` | `fill_user_database_location()` per account, read only | Only the folder name in `database_support.cpp` |
| `mimeset`, `setmime` | Through `libbe`, or an own `DatabaseLocation` | Nothing |
| Tracker, `InitMimeTypes()` (`TrackerInitialState.cpp`) | Through `BMimeType` | See below |
| `distro/settings/FileTypesModule.cpp:371` to `:460` | Opens the files itself, to know whether Defaults has something to do | Asks `DatabaseLocation` whether the account has own values for the fields it shows |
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
| Missing, the base had it, the system has it | Marker "removed" |
| Missing, not in the base | Not stored |
| Old bitmaps of a program's own type, next to a vector icon | Not stored |
| A type the system does not have, equal to the base | Not stored: the program is gone |
| Any other type the system does not have | Stored completely |

These are the decisions of the refresh that was tested over six starts, except the bitmaps. An account from before 23 Dec has no base; `BaseMaker` makes one in memory, as now. **When in doubt, a value is kept.**

**Once, and safe to interrupt.** The new folder gets an attribute "converted" as the very last step. Without it, the next sign-in does the work again. A value that is already in the new folder is newer and is not overwritten.

**When it fails** (full disk, an unreadable type, over the limit of 64 MB): it is logged, and tried again at the next sign-in. Until then the account sees the system's types. The choices are still in the old folder, so nothing is lost.

**A new account** has no old folder and is marked at once. **Root** (`/boot/system/var/root`) starts empty: only programs write there, and they fill it in again.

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
- **Login** (uid 0) converts with the calls the refresh uses: `r5_admin_open_nofollow()`, no links, no files with a second hard link, only files of the account, the limits on size and number. New files are made with `O_CREAT | O_NOFOLLOW`; before anything is written, the opened file must be a regular one of the account or of uid 0 without a second name, and is given to the account through the descriptor (`r5_admin_set_owner()`). Not `O_EXCL`: a conversion that was cut short goes on in the files it made. Login compares values by their bytes and never unflattens a message from a home.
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

A guest script with a small test program, for the rules: read, write, equal to the system, remove, set again, delete, lists, icons (vector and both bitmaps), supertypes, notices, a type made by the person, two programs writing at the same time. Haiku has `MimeTypeTest.cpp`; whether it builds in R5 is **not yet investigated**.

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
