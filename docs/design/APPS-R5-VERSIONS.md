<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Apps that use the old folders, and how they get an R5 version

Status: list and design, 25 Dec 2026. Since 26 Dec 2026 the ten apps are published, and all the files are in https://github.com/r5-operating-system/r5-apps. The owner decided on 25 Dec 2026 that R5 adapts these apps and publishes its own versions. The other choices, made the same day, are at the end.

## The problem

In Haiku everybody's files are in `/boot/home`. In R5 each person has a folder in `/boot/home/users/<name>`, and the system account keeps its files in `/boot/system/var/root` (`docs/MULTIUSER.md`, "Chosen home layout"). `/boot/home` belongs to root, so a person cannot make a file or folder there.

Apps from HaikuPorts go wrong in two ways:

1. **The install script.** All packages are installed for the whole computer, and their scripts run as uid 0. A script that asks for "the person's settings folder" gets root's folder. Its files end up where no person looks.
2. **The path in the program.** The source, a patch or the build put `/boot/home/...` in the program itself. The person cannot save there. No script can repair that.

A real case: installing BeShare in R5 gave the notification that its folder is `/boot/system/var/root/BeShare/` (boot 82 of the test computer, syslog lines 4090 to 4096).

## How far I looked

| What | How much |
|---|---|
| HaikuPorts recipes, patches and extra files | All 3932 recipes and all patches, commit `ae9548d`, 25 Dec 2026 |
| Binary packages (x86_64) | 286 of 4478: the native apps, games and libraries up to 12 MB, and packages the recipes pointed to. 101 of them contain `/boot/home` outside their documentation files |
| Program sources | 62 repositories, at their newest commit. HaikuPorts may build an older commit |

- The binary packages are not a random sample, so 101 of 286 says nothing about the other 4192.
- 14 suspects were too large to unpack and are known only from their recipe or patch: AbiWord, Claws Mail, FreeRCT, GemRB, GeoGebra, HaikuWebKit, OpenSupaplex, OpenMW, PureWriter, Return to the Roots, Scribus, TeX Live, Wesnoth and Whatsie.
- **None of these apps was started in R5 for this list.** Every "what goes wrong" below is read from code. Only the BeShare script was seen in a real run.

## What R5 already solves

R5 sets the XDG folders for the person's session (`distro/rest/data/system/boot/SetupEnvironment`). Programs that only fall back to `/boot/home` when those are missing should therefore be fine when they are started from the desktop:

- **Fontconfig** (asked for by 89 recipes). Its settings name `/boot/home`, but also the XDG font and cache folders, which are the person's own.
- **Claws Mail, AbiWord, dconf-editor.** Their patches set the XDG folders only when they are not set yet.

**Chat-O-Matic and BitlBee** give libpurple their own folder, so the old path inside libpurple is not used for accounts.

These need no R5 version. One start of each in R5 should confirm it.

## The list

"Loss" is how bad it is for the person: **high** (the app does not work, or files are at risk), **medium** (settings, scores or part of the app are lost), **low** (a wrong start folder, or something few people notice). "Last change" is the newest commit in the source; a dash means not looked up.

### A. Install scripts

| App | What goes wrong in R5 | Loss | Licence | Last change | Smallest right fix |
|---|---|---|---|---|---|
| BeShare 3.04 | The script makes the folders in root's home. The program itself also uses `/boot/home/BeShare` for downloads, shared files and logs (`ChatWindow.cpp:1148`), so a person has none of the three | high | Public Domain, with a part under the libsanta licence | 2012 | `find_directory()` in one function; drop the script |
| LibreSprite 1.1 | The script copies the program's data to `/boot/home/config/settings`. The program looks in the person's settings, next to its own binary and in `share`, not in the package's data folder. It finds no data | high | GPL-2.0 | - | Look in the package's data folder; drop the script |
| FilWip 2.0.0 | A cleaning tool. Its plugins go to root's settings and name old paths. Its list of folders it may never clean is the old home, so the person's home, `config`, settings and Desktop are not on it (`FileLooper.cpp:322`) | high | SPL, see "Licences" | 2022 | `find_directory()` for the list and the plugin paths; copy the plugins at first start |
| CudaText 1.234 | Data and Python plugins go to root's folder, and the program has `/boot/home/config/non-packaged/data/cudatext` built in | high | MPL-2.0 | - | Needs a build from source; HaikuPorts packs a ready-made binary |
| Yoshi 1.1 | Data goes to root's settings; the program reads `/boot/home/config/settings/fatelk` | high | BSD-like | 2023 | Path in the source, data at first start |
| yab BuildFactory 2.4.6 | The script makes `/boot/home/yab_work` and a settings folder as root, and gives everybody write access (`chmod 777`) to them. The program uses those paths | high | Artistic | - | Path in the source, work folder at first start |
| Gerbera 2.4.1 | The script moves the settings out of the system folder into root's, and `config.xml` names `/boot/home` | high | GPL-2.0 | - | A template in the package, settings at first start |
| Wesnoth 1.18.7 | Settings and saved games are built in as `/boot/home/config/settings/wesnoth-...`; the server folder goes to root | high | GPL-2.0 | - | `find_directory()` for the preferences folder |
| Papers, Yelp, Tuba, Clapper | The script puts the settings descriptions (GSettings schemas) in root's data folder. A GTK program stops when it misses its schema. It may work by luck when the GTK package's own script runs later | high | GPL-2.0 (Papers, Yelp), GPL-3.0 (Tuba, Clapper) | - | One word in the script: the system's data folder, as the GTK packages do |
| MidiSynth 1.8.1 | Key mappings and chords go to root's settings | medium | GPL-2.0 | Sept 2026 | Read them from the package's data folder |
| nnn 5.1 | Links to its plugins go to root's settings | medium | BSD-2-Clause | - | Same |
| Akku (chez_akku) 1.1.0 | Data goes to root's folder | medium | GPL-3.0 | - | Same |
| fpcupdeluxe 2.4.0 | The program is copied to root's `bin` folder | medium | LGPL-3.0, MIT | - | Install it as a normal app |
| Einsteinium 1.4.1 | The script starts the app's window and services as uid 0, and copies its start script to root's folder. A person gets no automatic start | medium | BSD-3-Clause | 2017 | A launch file for the person's session; no script |
| LibreOffice 24.8.7 | Makes a stray `/boot/home/config` owned by root; writes a build number in root's settings | low | MPL-2.0 | - | Drop the script; check first what the build number does |
| Icedove 160.0 | Only renames an old profile | none | MPL-2.0 | - | Nothing |

These scripts work for the whole computer and are fine: gcr, gsettings-desktop-schemas, gtk3, gtk4, Epiphany, librsvg, bash-completion, fpc, the XML packages for Perl, tuxtype2, dma, at, cronie, mdnsresponder, man, pcsc-lite, intel-microcode, lighttpd, nginx. MariaDB's script starts with `--user=user`, the name of the first account on an R5 image; when that account has another name it may fail.

Recibe, Snapshot, Beget, Bezilla, AFL++ and QuickTour also have such a script, but HaikuPorts has no x86_64 package of them.

### B. The path was added by the HaikuPorts recipe or patch

| App | What goes wrong in R5 | Loss | Licence |
|---|---|---|---|
| WeeChat 4.10.3 | Settings and logs cannot be saved | high | GPL-3.0 |
| OpenMW 0.51.0 | Settings and saved games cannot be saved | high | GPL-3.0 |
| OpenSupaplex 7.1.2 | Progress cannot be saved | high | GPL-3.0 |
| Arx Libertatis, OpenDUNE, GemRB, Commander Genius, Omnispeak, FreeRCT | Saved games and settings cannot be saved. For the games that need the original game's files, the person cannot put them in the place the game names | high | GPL-3.0 (Arx), MIT per its recipe (GemRB), GPL-2.0 (the others) |
| Postal, Return to the Roots | The game's own files are expected in a folder the person cannot make | high | GPL-2.0, GPL-3.0 |
| Git Cola 3.12.0 | Settings cannot be saved, and the person's git settings are not found | medium | GPL-2.0 |
| Gambit, Fuse, GLtron | Settings cannot be saved | medium | CC0, GPL-2.0, GPL-2.0 |
| Festival, qvim, ugrep, p11-kit | The person's own settings file is not read | medium | Festival's own, Vim, BSD-3-Clause, BSD-3-Clause |
| Lua, LuaRocks | Modules a person installs go to a folder they cannot write | medium | MIT |
| PrBoom+, Chocolate Doom | The person's own game files are not found in the usual folder | medium | GPL-2.0 |
| MiniDLNA | Its example settings share `/boot/home`, where R5 has no media. The homes themselves are closed to others | medium | GPL-2.0 per its recipe |
| Otter Browser, Scribus, Whatsie, Frescobaldi, Csound, minicom, pkg-config, Perl, TeX Live | Extra dictionaries, fonts, plugins or search folders of the person are not found | low | various |

GeoGebra also asks for the settings folder at build time. Whether that path reaches the program was not looked into.

In these patches `/boot/home` is only used when asking the system fails, so they are fine: Unreal Speccy Portable, Luanti, Lugaru, Instead, ScummVM, Colobot, Benettris, StreamRadio, USB Deskbar. Extreme Tux Racer has the same code with the test the wrong way round, so it does use the old path (medium).

### C. Native apps with the path in their own source

For the first two rows the packaged program never asks the system for a folder, so this is certain from the binary.

| Apps | What goes wrong in R5 | Loss |
|---|---|---|
| A-Book (MIT, 2019), BeMines (MIT, 2025), BeDC (BSD-3-Clause, 2015), Bong (freeware, 2018), BSAP (GPL-2.0, 2019), DjVuViewer (GPL-2.0, 2018), Globe (GPL-2.0, 2024), LightsOff (MIT, 2018), Moe (GPL-2.0, 2025), MrPeeps (MIT, 2023), ScriptureGuide (GPL-2.0 and MIT, 2016), Shredder (MIT, 2018), FlyingTroll (MIT, 2019) | Settings, scores, notes or bookmarks cannot be saved | medium |
| RemoteControl (licence unknown, 2017), HelpViewer (no right to change it) | Same | medium |
| BeFAR (Public Domain, 2017), Butterfly (see below), Clockwerk (GPL-2.0, 2019), Dockbert (BSD-3-Clause, 2025), RunProgram (MIT, 2017), Seeker (MIT, 2023), SimplyVorbis (own free licence, Sept 2026), TakeNotes (GPL-2.0, 2025), Pogger (MIT, 2022), Paladin (MIT, 2025), yab IDE, yab Localizer (Artistic) | Settings or the app's own work folder cannot be saved | medium |
| Beam (GPL-2.0, May 2026) | The first mail folder is `/boot/home/mail`, which it cannot make. What it does then was not looked into | medium |
| HARE (MIT, Dec 2026), Filer (MIT, 2025), PhotoGrabber (MIT, 2022), Medo (MIT) | The suggested folder for new files does not work. The person can choose another | medium |
| QueryWatcher (Public Domain, 2017) | Trash and spam are not recognised | low |
| Vision (MPL-1.1, Nov 2026), BePDF, Becasso, BeScreenCapture, Beton, Genio, HaiQR, HaiPO, TrackerGrep, ThemeManager, BAfx, BeManFM, CommandTimer, VCardPeople, Friss, VNCServer, UltraDV, Sequitur, TrackGit | A wrong start folder, an example or a log file | low |

## Licences

R5's own changes are MIT. The app keeps its licence. For a GPL app the finished program stays GPL, and R5 has to offer the full source with it: the original source archive, HaikuPorts' patch and ours, next to the package.

| Licence | Can R5 publish a changed version? |
|---|---|
| MIT, BSD, Public Domain, CC0, Artistic, MPL, LGPL, GPL | Yes, with each licence's own duties (texts, notices, source, for some a changed name or a note that it was changed) |
| BeShare | Yes. The libsanta part is free for free software and for shareware under 25 dollars |
| FilWip (SPL) | Yes: section 2.2.1 allows changed versions when we say it is changed and not the author's, and release the author from liability. It is not a standard licence, so it needs a row in `docs/LICENSING.md` first |
| **RemoteControl** | **No, not now.** HaikuPorts lists the licence as unknown |
| **HelpViewer** | **No, not now.** Its licence allows use, copying and sharing, but does not mention changing it. We would have to ask the author |
| **WonderBrush, the package** | **No.** That is a commercial-style licence from 2005. The later source has its own terms, which I did not check |
| PureMail (HDPL 1.0) | Not without a careful look: the licence has its own rules for AI. Leave it out |

This is a first reading, not the licence check that `docs/LICENSING.md` asks for before a component is added. That check happens per app.

## The design: R5 versions

### Where it lives

One folder per app in the repository r5-apps, `<name>/` (until 26 Dec 2026 in this one, `distro/ports/<name>/`):

- `<name>.ref`: the source address and its sha256, the HaikuPorts commit, and the HaikuPorts version we started from;
- `patches/`: HaikuPorts' own patch when we need it, unchanged, and our patch as a separate file;
- `build-<name>.sh`: builds the package, on the pattern of `distro/coreutils/build-coreutils.sh`;
- `README.md`: what we changed, why, the licence, and when our version can go away.

The app's source is not stored in git; the script downloads it and checks the hash. A recipe or patch taken from HaikuPorts (MIT) gets the two `Ported-from` lines in its commit.

### How an app is changed

- Ask the system for the folder when the program runs (`find_directory()`), never when it is built.
- Files that every person needs stay in the package's data folder and are read from there. Only files a person changes are copied to their own folder, by the app at its first start.
- No install script for a person's files. A script stays only when it does something for the whole computer.
- Nothing is moved without asking. Files that an old script left in root's folder stay there.

### Name and version

- **The same package name as HaikuPorts.** Other packages that need the app keep working, and there are never two versions of it installed.
- **Version `<upstream>.r5.<n>-1`**, as R5 already does for coreutils (`9.11.r5.1`). `beshare-3.04.r5.1-1` is newer than 3.04 and older than 3.05.
- **R5 wins because of the source, not the number.** R5's source has priority 1 and HaikuPorts 10 (`distro/apps/appsolutely/repository_infos/haikuports`), and the lower number wins.
- **An installed HaikuPorts app does not change by itself.** R5 remembers where a package came from. Appsolutely shows "Now also from R5", and the person chooses "Switch to R5" (owner, 22 Dec 2026).
- **One vendor name.** Haiku's repository tool refuses two vendors in one repository, and R5's packages now use both "R5OS" and "R5 Operating System". They need one name before the repository exists.

### Getting it to people

1. The lead builds the package and tests it as an administrator and as a standard account.
2. After the owner's OK, `scripts/publish-package.sh <file> app` puts it on GitHub and records its hash. The role `app` means that it is not in the R5 image.
3. It is added to R5's online package repository, and Appsolutely shows it.

**Step 3 does not exist yet.** R5 has no online package repository ([#4577](https://github.com/r5-operating-system/r5os/issues/4577), [#4576](https://github.com/r5-operating-system/r5os/issues/4576)). Until then an R5 version can only be downloaded from GitHub and installed by hand. In Appsolutely these apps come under R5 as their source, following the labels in [#5732](https://github.com/r5-operating-system/r5os/pull/5732), which is still open.

### Keeping up with HaikuPorts

A script, `scripts/check-ports.py`, compares each `.ref` file with HaikuPorts' current list:

- a newer version there: it says which app is behind;
- the newer package no longer contains `/boot/home` and has no script for a person's files: it says that our version may be able to go.

It runs once a week and with every release. The lead turns what it says into an issue. The same scan can go over new HaikuPorts packages to find new cases.

### What it costs

- **Per app, once:** a licence check, a build script, a small patch, and a test with two accounts.
- **Per app, for as long as we have it:** every new upstream version is a new build and test. Until we do that, a person with the R5 version does not get HaikuPorts' newer one. For a program that uses the network, that includes security fixes.
- Old native apps cost little, since most of them hardly change. WeeChat, LibreOffice or a GTK app costs far more.

So an app gets an R5 version when a person loses something and somebody would use it, not because it is on the list.

## The alternative: R5 runs the personal part for each account

R5 would run a package's script again for each person: at sign-in, for a new account, and after an install. The package from HaikuPorts stays as it is.

| | |
|---|---|
| **Solves** | Scripts that only copy or link files and ask the system for the folder: nnn, MidiSynth, Akku, Papers, Yelp, Tuba and Clapper. That is 7 apps |
| **Solves in part** | FilWip gets its plugins, but the paths in them and its list of protected folders stay wrong. CudaText gets its settings, but not its data |
| **Does not solve** | BeShare, LibreSprite, Yoshi, yab BuildFactory, Gerbera, Wesnoth, and everything in lists B and C. There the old path is in the script or in the program |

**Security.** The script must run as the person, never as uid 0 in somebody's home. The package service can already start a script that way (`run_program()` with `drop` in `CommitTransactionHandler.cpp`). What remains:

- Code from a package would run in every account, also for people who never use the app and did not choose it. A program they start is their own choice; this is not.
- A script does not say which part is personal. Running all of it as a person fails halfway at the system part. We would need a list per package, which is upkeep again.
- Scripts may show windows, start programs or overwrite a person's changes the second time. Einsteinium starts programs and CudaText overwrites settings.

**My advice is not to build this.** It adds a permanent way for packages to run code in every account, and it helps 7 apps. Four of those need one changed word.

### A third way, for later

R5 could translate the old path for a person's programs, so that `/boot/home/config/...` means their own folder. `r5_update_old_home_path()` in `libr5storage.so` already does that for paths saved by a few R5 programs. In the system library it would help most of lists B and C without new packages.

It also comes close to the owner's rule "No compatibility links in `/boot/home`". It could hide mistakes, and it needs a design of its own: which programs, what root sees, and what a script sees. It is worth a separate study only if the number of R5 versions grows too large.

## Which apps first

1. **BeShare.** The owner ran into it. One function to change, no script left, and a person gets downloads, shared files and logs back.
2. **LibreSprite.** From the code it cannot find its own data for anybody. The fix is a few lines and is a good test of a larger program that is built with CMake.
3. **FilWip.** The only one that deletes files while its list of protected folders is wrong.
4. **BeMines.** Two lines, MIT. It shows how cheap the dozen small native apps in list C are.

Before building LibreSprite and BeMines, start the HaikuPorts packages once in R5 to confirm what the code says. Papers, Yelp, Tuba and Clapper come next: the same one-word fix, four times.

## HaikuPorts and AI

Looked up on 25 Dec 2026. Nothing was sent to anybody.

- HaikuPorts' [pull request template](https://github.com/haikuports/haikuports/blob/master/.github/pull_request_template.md) begins its list with: "You are not a robot." It was added in May 2026. The policy page in their wiki has no rule about AI.
- Haiku's [policies](https://www.haiku-os.org/community/organization/policies/) refuse work under unclear licences and say that this "includes most content produced with the use of LLMs".
- There was a long [mailing list discussion](https://www.freelists.org/post/haikuports/LLMs-policy) and a [forum thread](https://discuss.haiku-os.org/t/on-llm-policy-of-haikuports/19269) in May 2026. I could not read how the mailing list discussion ended.

I found no written ban at HaikuPorts, but the first line of the template is clear enough: do not offer them these fixes. Whether somebody may tell them about the problems, without code, is a later question for the owner.

## Decided (owner, 25 Dec 2026)

1. R5 versions of the apps only. Scripts are not run again for each account, and the old path is not translated.
2. First: BeShare, LibreSprite, FilWip and BeMines. Then Lights Off and TakeNotes. Butterfly was chosen too, but falls off: only HaikuPorts' recipe calls it MIT. Its source has no licence file, and its README says "Freeware" and "All rights reserved".
3. An app gets an R5 version when a person loses something and somebody asks for it or uses it. The list is not a list of work to do.
4. Build and test the first four now. Publish them when R5's online package repository exists.
5. Then Pogger, Mr. Peeps, A-Book and PhotoGrabber. The owner chose layout B of each mockup (`pogger/docs/mockup` in r5-apps, and so on).
5. The next ones, on the same day: Lights Off, TakeNotes and LibreSprite. Butterfly was on that list too and falls off, because its source has no licence. Another app comes in its place.
6. On 26 Dec 2026: seven small games with an MIT licence for the store, each a package of its own: Snake, Rockfall, Peggy, HexVexed, Nonogram, Flood and Untangle (`games` in r5-apps). Sudoku, Spider and FreeCell were offered too and fall off.
