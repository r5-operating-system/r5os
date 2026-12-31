<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# Apps from other makers in Appsolutely

A design, written on 31 Dec 2026. The rules, the example app and the check (S1 and S2) are written, and the owner agreed with what a maker sees (31 Dec 2026). Nothing is public yet: that needs a separate yes from the owner. It says how somebody who is not in the R5 team gets an app into Appsolutely, and what R5 has to make for that. The store itself is in `docs/design/APPSOLUTELY.md`.

## In plain words

A maker sends us the address of the source code, a build recipe and what the store has to show. Computers check it, a person looks at it, and R5 builds the package. After that the app is in Appsolutely. An update goes the same way and is quicker.

We start on GitHub, because everything that is needed is there already: accounts, a place to talk, and computers that can build. An account system of our own can come later.

## What there is now

| Part | How it works |
|---|---|
| Apps from HaikuPorts | Appsolutely shows them. Other people run that project, with their own rules |
| R5's own apps | We build the package, publish it with `scripts/publish-package.sh`, and add the texts and pictures to `distro/appsolutely/apps.json`. `apps.r5os.org` takes it over every hour (`distro/packages/README.md`) |
| An app from somebody else | A pull request on `r5-apps`. It then becomes an app of R5, which we have to keep up ourselves |
| A way for makers to put their own app in the store | None |

## What a package may do

This decides the whole design. When R5 installs a package, `package_daemon` runs the scripts that the package names, with all rights (`CommitTransactionHandler::_RunPostInstallScripts()`). A package can also add a job that starts with the computer, a driver, or an add-on that is loaded into other programs. The administrator says yes to an install, but cannot see any of this.

So a package from somebody else is built by us, from source that anybody can read, and an ordinary app may not have these things:

| Not in an ordinary app | Why |
|---|---|
| Scripts after installing or before removing | They run with all rights |
| Jobs and services for `launch_daemon` | They start without being asked |
| Drivers, file systems and other files for the kernel | One mistake stops the computer |
| Add-ons for the input server, app_server or the media server | They run inside the system |
| Users, groups, setuid files, and files that everybody can write | They change who may do what |
| A package that replaces, or says that it provides, something of R5 or HaikuPorts | It would take the place of a system part |
| A copy of a library that R5 has | It misses R5's repairs |

An app that needs one of these can still be sent in. The check then stops, and a person decides. A Translator, a Tracker add-on or a screen saver is in this group, because other programs load it.

## The road of an app

1. **Open a request.** The maker makes a pull request on a new public repository, `r5-operating-system/appsolutely-apps`, with one folder for the app. A template asks what is needed.
2. **The check.** It takes minutes and says in plain words what is wrong.
3. **The build.** R5 builds the package from the source, at the exact commit that the folder names.
4. **The look.** The app starts in R5 in QEMU, and the check makes a screenshot. A person of R5 tries it and reads what is unusual.
5. **In the store.** After the yes, the package goes to R5's server and the app is in Appsolutely within the hour.

### What the folder holds

| File | What it is |
|---|---|
| `app.json` | Name, one line about the app, the description, the category, the website, where to report a problem, on which systems it works, and the GitHub names of the people who may send an update. The same fields as `apps.json` now, so the store needs no second format |
| `<name>-<version>.recipe` | How it is built, in the format of HaikuPorter that Haiku developers know. It names the source and its checksum |
| `icon.hvif` | The icon |
| `screenshots/` | One to five pictures of the app in R5 |
| `licenses/` | Only when R5 has no text of the licence: HaikuPorter stops without it |

### What the check looks at

- The package has only files that belong to the app, and nothing from the table above.
- The licence is named and its text is in the package. The source code can be downloaded and has the checksum of the recipe.
- The name is not taken, and does not look like that of another app or of R5.
- The app has a signature, an icon and a version that is higher than the last one.
- It links only to libraries that R5 or its own packages have.
- It starts, shows a window and closes when it is asked to.
- The texts are there in English, and the pictures have a good size.

### How the check works (S2)

`check/check.py` in `appsolutely-apps` is one program without other packages. A maker runs `python3 check/check.py apps/yourapp`, and GitHub runs the same for a pull request. Each point says which file, what is wrong and how to repair it. Three answers are possible: something to repair, a person at R5 decides, or in order. While a person has to decide, the mark on GitHub stays red, so nobody merges it by mistake.

**It runs nothing of the submission.** HaikuPorter reads a recipe by running it in a shell (`ConfigParser.py`), so the check can't use HaikuPorter for that. It reads the ordinary lines as text, and a person reads every other line. The source code is downloaded with a limit, from the public internet only, and its archive is only listed. Links are named and not followed.

| Point of the list above | In the check | Not in it |
|---|---|---|
| Only files of the app, nothing from the table | From the recipe, and from the package with `--package` (`package list -a`) | The package exists only after the build (S3) |
| Licence and source code | The name, a text for it, the download, the checksum, the folder in the archive | Whether the licence is the one of the source: a person |
| The name | Against the names of R5, HaikuPorts and the other apps, also names that look alike | |
| Signature, icon, version | Version against the one before; icon from the folder; signature and icon of the program with `--package` | |
| Libraries | A copy of a library that R5 has, with `--package` | A missing library: HaikuPorter's own policy check looks at that in the build (`Policy.py`, with `-S`) |
| Starts, shows a window and closes | | S3 |
| Texts and pictures | The fields and lengths, no HTML, PNG, 160 by 100 up to 3840 by 2160 pixels, 5 MB | Whether it is English: a person |

**A pull request.** It may change the folder of one app only. An update has to come from somebody in `maintainers` of the version that is in the store. A new name in that list goes to a person. The program and the list of names come from the main branch, the token can only read, and there are no secrets. One limit: a pull request can change the workflow for its own run. So the person who merges looks at the list of changed files, and the build of S3 runs the check again from the main branch.

**The names that are taken** are in `check/names.txt`, about 20,000. `scripts/appsolutely-names.py` here writes that file, with the reader of `check-package-requires.py`. Run it again now and then.

**Reused:** the reader of HVIF from `generate-writan-icons.py` and the comparing of versions from `check-package-requires.py`, copied because the check has to work without this repository.

### Building code of somebody else

A build runs that person's code. It gets a computer that is made for the one build and thrown away after it, without passwords, without our keys, and without the network once the source is there. The step that puts a package on our server is a separate one. It only takes a package that a person has approved, and compares its checksum with the one that was checked.

## Updates

The maker sends a pull request with the new version. Only the people named in `app.json` may do that. A person looks at every version before it goes into the store, also when the check is green (the owner wants every app checked, 31 Dec 2026). For an update that is the difference with the version before. When a new person is added, or an app changes hands, we ask the earlier maker first.

## A source of its own

Apps from other makers get their own package source on `apps.r5os.org`, next to the one with R5's apps.

- `package_repo` accepts only packages with the vendor of the source. In R5's own source everything has to say "R5 Operating System", which would be wrong for the app of somebody else.
- R5 remembers where an installed package came from, and updates come from there (`PackageSource`). An app from another maker can so never replace a part of R5.
- The row "Enhanced for R5 Operating System" stays for our own apps.

In the store a person sees one shop, not three. The page of an app gets two things: who made it, and "Report a problem", which opens the page that the maker named. Whether HaikuPorts' data has a maker that can be shown the same way was not looked into.

## Works on: R5, Haiku, RenkuOS and air/OS

Owner, 31 Dec 2026: the page of an app says on which systems it works. The maker says so when the app is sent in, the check compares it, and R5 can correct it behind the store. Mockup: `docs/design/appsolutely/works-on-mockup.html`, with made-up apps.

**Why.** The systems are close to each other and not the same. An old app that was built with gcc2 runs only on 32-bit Haiku, and R5 has only 64-bit versions. An app that uses the R5 kits needs R5. air/OS has calls of its own (owner); which ones was not looked into.

**On the app's page** it is one line, "Works on", in the list "Information" that is there already (the owner: compact, with small check marks). It has the four systems, R5 first, each with a small sign. The reason is in the tool tip.

| Sign | Answer | When |
|---|---|---|
| Green check mark | Works | The maker or somebody of R5 started this app on that system and used it. The tool tip says who |
| Red cross | Does not work | The check found the reason, or somebody tried it |
| Gray dash | Not checked | Everything else. We never guess |

The three signs have different shapes, so nobody has to see the colours. A screen reader gets the answer in words.

**What the check can find by itself.** It reads the package and the programs in it:

- the kind of processor, and gcc2;
- the libraries, and the calls that each program takes from them, next to a list of what a system has.

A missing library or call proves that an app does not work. When nothing is missing that proves little, so the check never says "Works". For R5 the app is started. For the other systems it needs a list of libraries and calls of a released version, made from that system's own packages.

**The maker answers it when the app is sent in:** for each system "Works", "Does not work" or "I don't know". That is part of `app.json`, and an app without these answers is not complete. "Works" means that the maker started the app there and used it.

**The check compares.** When the maker says "Works" and a library or call is missing, the check says which one, and the maker changes the app or the answer. For R5 we always start the app ourselves.

**Behind the store** a person of R5 can correct an answer later, for example after a report. The store then follows that, until the maker sends a new version.

```json
"works_on": {
	"r5": { "state": "works", "version": "1.2", "by": "r5" },
	"haiku": { "state": "works", "version": "1.2", "by": "maker", "note": "64-bit" },
	"renkuos": { "state": "unknown" },
	"airos": { "state": "unknown" }
}
```

An answer belongs to a version. An update shows the earlier answers and asks whether they still hold. The tool tip names the version that was tried, such as "Tried with version 1.2".

**What R5's store does with it.** An app that does not work in R5 can still be found. Its button is gray and says "Not for R5", with the reason. It is not on the front page and not in a category.

**Apps from HaikuPorts** have no such answers. Their page shows the line only when we know something. The gray button works for them too, because the kind of processor is in every package.

**The names** of the other systems are in plain text, without their logos. They are named to help people, and nobody there checked or approved it. When a project wants to set the answers for its own system, it can: it gets the same screen for its own column.

## When something is wrong

| What | What we do |
|---|---|
| The app does not work any more in a new R5 | The maker gets a message. After 30 days the app is hidden until there is a new version |
| Nobody keeps the app up | It stays while it works. Somebody else may ask to take it over |
| The app is harmful, or breaks a licence | We take it out of the source at once and tell the maker why. That does not remove it from computers where it is installed. Telling those people needs a list in the store that does not exist yet |
| We say no | We say why, in the request, and the maker can answer |

## The rules for an app

Chosen by the owner on 31 Dec 2026, one by one:

1. Only open source. We build every package from the source.
2. No advertising. A donation link is allowed.
3. Statistics and personal data are sent only after the person says yes. The page of the app says what is sent.
4. No sexual content and no gambling for real money, next to what is never allowed: hate, illegal content, and names or pictures of somebody else.
5. An app that was made with AI is welcome, and the maker does not have to say so.
6. The app has to work. We do not refuse an app for its looks.
7. An app that stops working in a new R5 is hidden after 30 days without a repair.
8. The owner gives the last yes, for every app and every update, after a short advice with a picture.

The text for makers is `RULES.md` in `appsolutely-apps`, in the tone of the website.

## What R5 has to make

| Step | What | Depends on |
|---|---|---|
| S1 | The rules, the repository with the template, and one example app that a maker can copy | Nothing |
| S2 | The check, as a program that a maker can also run on their own computer | S1 |
| S3 | The build, on a computer that is thrown away | #6609 and #6615, then a trial ("What S3 needs" below) |
| S4 | The second source on the server, and in R5 | S3; needs a new version of R5 |
| S5 | The page on the website and a chapter in R5Book, "Putting your app in Appsolutely" | S1, S2 |
| S6 | Maker, "Report a problem" and "Works on" on an app's page, and the gray button | The owner's yes on the mockup |
| S7 | The lists of libraries and calls for Haiku, RenkuOS and air/OS | S2 |

Two or three apps of our own go through it first, from the request to the update. After that we invite a few makers whom we know, and then it opens for everybody.

**The largest piece is S3.** Today somebody needs a whole Haiku tree to build an app for R5 (README of `r5-apps`). That is too much to ask from a maker. An easy way to build an app, in R5 itself or with one download, helps every developer and not only this store.

## What S3 needs

Looked into on 31 Dec 2026. Tried in R5 in QEMU the same day, build 10134.

**Building on R5 itself has to wait** for two repairs. Until both are in, `make`, a recipe and HaikuPorter can't work on R5, and `appsolutely-apps` stays private.

- `haiku_devel` and `makefile_engine` can't be installed on R5 ([#6609](https://github.com/r5-operating-system/r5os/issues/6609)).
- GCC crashes on R5 because of a fault in R5's runtime loader ([#6615](https://github.com/r5-operating-system/r5os/issues/6615)).

The example app itself works: Tally was compiled in R5 by calling the parts of the compiler by hand, and it counts, resets and remembers its number. The tests of the check pass in R5 too.

**Can it work?** Every part exists. Nobody was found who runs HaikuPorter in a virtual machine on GitHub, and nobody tried it with R5. So a trial comes first, after the two repairs.

| Question | What is known | Source |
|---|---|---|
| Does Haiku run in a virtual machine on GitHub? | Yes. Two ready-made actions do it with QEMU | `vmactions/haiku-vm`, `cross-platform-actions/action` (both MIT) |
| How long does that take? | About 35 to 80 seconds for a whole job that starts Haiku R1/beta6, copies files in and runs a small test | The test run of `vmactions/haiku-vm` of 31 Dec 2026, run 52889277871 |
| How large is GitHub's computer? | 4 processors, 16 GB of memory, 14 GB of disk. Free for a public repository | GitHub's documentation, "GitHub-hosted runners" |
| Is a virtual machine allowed? | It works, but GitHub calls it "not officially supported", at your own risk | The same documentation |
| Licence of HaikuPorter | MIT | `LICENSE` in `haikuports/haikuporter`, commit `7c91303` |
| How does it get into R5? | As the package `haikuporter` of HaikuPorts (1.5.3). It needs Git and Python 3.14 | The HaikuPorts repository file of 31 Dec 2026 |
| Compiler and `make` | Not active in the image. `gcc` and `make` come from HaikuPorts, `haiku_devel` and `makefile_engine` from nowhere yet | #6609 |

**What it needs**

1. **An R5 image that starts without a person.** The two actions have images of Haiku, not of R5. Ours needs a way in for the commands, and it has to skip the first Sign in. The download of Alpha 1 is 816 MB as `.iso.xz`, so GitHub has to keep the image between builds.
2. **All rights inside the virtual machine.** HaikuPorter builds in a folder of its own that it mounts and enters with `chroot` (`ShellScriptlets.py`). In R5 an ordinary person may not do that, so the build runs as root. That is acceptable only because the machine is thrown away.
3. **A folder in the shape that HaikuPorter knows:** a file `FormatVersions`, and a category with a `-` in its name. It skips a folder called `apps`, so the build puts the app in a folder such as `r5-apps/`.
4. **Network first, then none.** The source code and the packages for the build are fetched before the build. After that the virtual machine has no network. How QEMU's network is turned off at that moment was not looked into.
5. **The package goes out as a file** with its checksum. A separate step publishes it after the owner's yes.

**Not looked into:** how long an R5 image takes to start on GitHub, how long a build of a real app takes, whether HaikuPorter runs in R5 without changes, and what GitHub does when it stops virtual machines. If it does, the same steps can run on a computer that we rent.

**First step of S3,** once #6609 and #6615 are in: the lead builds Tally with HaikuPorter by hand in R5 in QEMU. That proves the recipe, and points 2 and 3.

## Later

- **An account for makers and sending in through the website,** without GitHub. That needs accounts, sign-in, mail and care for people's data.
- **Apps without open source.** We cannot build those, so they need a signature of the maker and a limit on what a program may do. R5 has no such limit now; permissions per program are on the roadmap.
- **Paid apps.** That needs a payment company, taxes, refunds and support.

## Not looked into yet

1. Which duties an app store has under European law, such as a contact address and a way to report an app. This has to be clear before the store opens for everybody.
2. How many apps one person can look at in a week. We learn that from the first ones.
3. Which calls and libraries air/OS and RenkuOS have that the others do not, and whether their packages can be read by a program without asking.
4. Reviews and stars for these apps: the review server exists, but is closed.
