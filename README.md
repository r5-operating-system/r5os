# R5 Operating System

**Same soul. Fresh pixels.**

R5 is a desktop operating system built on [Haiku](https://www.haiku-os.org/),
the open-source successor of BeOS. It keeps what made BeOS feel quick and
simple, and adds what you expect from a computer today: a modern look,
an account for everyone in the house, Wi-Fi, a word processor, and a
graphics chip that finally gets to work.

<p align="center"><img src="docs/screenshots/settings-game-controllers.png" alt="The R5 desktop with Settings open on Game controllers" width="800"></p>

## Try it or install it

Start R5 from a USB stick and you get a welcome screen. Choose Try R5 to
look around without changing anything on your computer, or Install R5 to
put it on a disk.

The installer can use a whole disk or the free space next to Windows. It
tells you what's already on each disk and sets up your account while it
copies. After the restart your computer starts R5 by itself. Windows
is still there: press Space or Esc while R5 starts and pick it from the
menu.

## A desktop that looks the part

**Yellow tabs. Modern everything.**

Windows have a new R5 frame, a soft shadow and frosted glass, and they
fade in and out. Your graphics chip draws all of it. If that's a bit
much, choose Quiet, Balanced or Glassy in Settings.

The Theme page gives you light or dark, your own accent colour, and
round or square corners. The Deskbar can float on the desktop as a glass
bar, or stay Classic.

Plug in a second monitor over HDMI and your desktop gets bigger. Drag the
screens into place in Settings, give each one its own wallpaper, or
stretch one picture across all of them.

GPU drawing and multi-monitor work On Selected Hardware for now. Other
computers and virtual machines get the same desktop drawn in software,
and Safe mode in the boot menu always brings back the classic drawing.

## Every setting in one window

Settings has it all in one place: Display, Theme, Wallpaper, Power,
Wi-Fi, Network, Bluetooth, Printers, Notifications, Game controllers and
more. A change takes effect right away. Revert puts back what you had
when you opened the page, and Defaults puts back the factory setup.
About R5 is there too, with What's new. No more digging through a
dozen separate preference programs.

## Your own account

Everyone who uses the computer signs in with their own account and gets
their own files and settings. Lock the screen when you step away, or
switch to someone else while your programs keep running. Visitors can
use the Guest account, and everything they do is wiped when they log
out. The Shared folder on the desktop is for files everyone may see.

You're the administrator, not root. When a program wants to change
something for the whole computer, R5 dims the screen and asks first. In
Terminal you type `sudo` in front of a command. Forgot your password?
Start in Safe mode and set a new one.

## Writan, our own word processor

Write a letter, a report or a school assignment with styles, lists,
tables, pictures, footnotes and a table of contents. Writan opens and
saves Word and OpenDocument files, and leaves alone whatever it can't
show yet.

When you write a text together, turn on Track changes and add comments
next to the page. Writan checks your spelling in English, Dutch and
French, fixes common typos as you type, and writes equations: type a/b,
press Space, and it's a fraction.

## Your files

Tracker got its biggest update in a long time. Icons line up on a grid,
documents and PDFs show their first page, and Space gives you a quick
look at any file. Folders show how big they are, and you can rename a
batch of files in one go.

Zip, tar, 7z, rar and cab archives open like a folder, so you can take
out the one file you need without unpacking the rest.

A USB stick belongs to whoever plugs it in, so you can save, rename and
delete on it. exFAT cards are writable, Realtek SD card readers work,
and Windows drives open too.

## Online

Join a Wi-Fi network from Settings, with WPA3, and Wi-Fi 6 on MediaTek
MT7921 and MT7922 cards. Set up IPv4, IPv6 and your own DNS servers if
you want to. R5 finds the computers, printers and AirPlay speakers on
your network, and opens shared folders on Windows computers.

Print to AirPrint and IPP printers without a driver, or save as PDF.
Settings shows your printers, their ink and your print jobs. Your music
plays on AirPlay 1 speakers.

Aomi is our own web browser, built on the Servo engine. It's
Experimental, so WebPositive is still the default.

## Play and listen

Plug in or pair a PlayStation, Xbox, Nintendo or 8BitDo controller.
Settings shows a picture of your own controller and lights up the
buttons as you press them. On a DualSense you can feel the rumble and
the trigger effects.

USB sound cards are steadier, and HDMI and surround sound work. For
making music, choose Low latency or Pro audio. MIDI 2.0 devices are supported,
and MIDI Monitor shows every message your keyboard sends.

Vulkan and OpenGL programs run on the graphics chip On Selected
Hardware, with no Linux kernel underneath. Games made with SDL can draw
with Vulkan too.

## Quick on modern processors

R5 is made for 64-bit AMD and Intel processors. It uses AVX2 and FMA
when your processor has them, gives busy programs the fast cores, lets
idle cores sleep, and loads the latest microcode from AMD or Intel at
every start. It starts quickly and stays quick all day. You'll
probably never notice any of this, which is rather the point.

You need a 64-bit processor with x86-64-v2: an Intel Nehalem, an AMD
Bulldozer or anything newer. R5 also runs in VirtualBox, with the Guest
Additions built in, and in QEMU.

## Your Haiku programs still run

R5 keeps Haiku's programming interfaces, so Haiku programs run as they
are. R5's own kits sit next to them, and the R5Book in
[`docs/r5book/`](docs/r5book/) explains how to use them.

## What's coming

- HiDPI scaling, for sharp text and icons on high-resolution screens.
- A redesigned Deskbar.
- Bluetooth LE Audio and Auracast.
- Brightness keys, the other function keys, and sleep on laptops.
- GPU drawing on more graphics chips, starting with Intel, and Wi-Fi on
  more cards.

These are plans. They are not in the current build yet.

## Status

R5 is in development and there is no public release yet. The current
version is 2026.1-dev, build 10098. AMD64 comes first; ARM64 and RISC-V
come later.

## R5 and Haiku

R5 is built on Haiku, but it is an independent project. It is not an
official Haiku distribution, and it is not affiliated with or endorsed
by the Haiku Project. See [`distro/DISCLAIMER.txt`](distro/DISCLAIMER.txt).

The name R5 is a nod to BeOS R5. It does not mean that R5 is BeOS, a
continuation of BeOS, or a Haiku release. Haiku and BeOS names and logos
belong to their owners.

We regularly bring in fixes from Haiku's source code. R5 is developed
with AI tools, and the Haiku Project does not accept contributions made
or changed with AI, so R5's own changes stay in R5.

## For developers

Everything below is for people who build R5 or work on it. If you want to
send a change, read [`CONTRIBUTING.md`](CONTRIBUTING.md) first.

### Trying it

R5 Operating System is built from source; there are no downloads yet. After a build (see below) you can:

- **Run it in VirtualBox.** Use [`scripts/run-vbox-r5.ps1`](scripts/run-vbox-r5.ps1) on Windows, and see [`docs/vbox.md`](docs/vbox.md). With a bridged network adapter this is the way to test real home-network features such as IPv6 and printer discovery.
- **Run it in QEMU.** Use [`scripts/run-qemu-r5.sh`](scripts/run-qemu-r5.sh). QEMU's default user-mode network is not a real home network.
- **Boot it from USB.** Build the `r5-anyboot` image and write it to a USB stick. Check the target disk twice before writing.

### Building

Haiku does not build natively on Windows. Use Linux, or WSL with Ubuntu on Windows. Keep the checkout on the Linux file system (for example `~/Projects/R5OS`), not under `/mnt/c`: the Windows file system is case-insensitive and slow for this.

Install the build tools:

```bash
sudo apt update
sudo apt install git nasm autoconf automake texinfo flex bison gawk \
  build-essential unzip wget zip xorriso mtools python3 \
  zlib1g-dev libzstd-dev
```

The full list of what Haiku needs is in [`haiku/ReadMe.Compiling.md`](haiku/ReadMe.Compiling.md).

Get the sources and Haiku's build tools, and install `jam`:

```bash
git clone https://github.com/r5-operating-system/r5os.git ~/Projects/R5OS
cd ~/Projects/R5OS
git clone https://review.haiku-os.org/buildtools
make -C buildtools/jam
(cd buildtools/jam && ./jam0 -sBINDIR="$HOME/bin" install)
export PATH="$HOME/bin:$PATH"
```

Build an image:

```bash
./scripts/build-image.sh r5-raw
```

`build-image.sh` copies the R5 Operating System changes from `distro/` into the Haiku tree, configures the build on the first run, and runs `jam`. The result lands in `haiku/generated.x86_64/`.

| Profile | Use it for |
|---|---|
| `r5-raw` | A disk image for QEMU, or for converting to a VirtualBox disk |
| `r5-anyboot` | A bootable ISO or USB stick |
| `r5-vmware` | VMware |

### How the repository is organized

| Path | What it holds |
|---|---|
| `distro/` | Everything R5 Operating System adds or changes: version, What's new, artwork, apps, drivers and system components. These files are copied into the Haiku tree at build time. |
| `haiku/` | The Haiku source tree that R5 Operating System builds on. |
| `docs/r5book/` | The R5Book, a developer guide in the style of the Be Book. |
| `docs/` | Design notes and contracts: [roadmap](docs/ROADMAP.md), [graphics](docs/GRAPHICS.md), [multi-user](docs/MULTIUSER.md), [Settings](docs/SETTINGS.md), [icons](docs/ICONS.md), [shared libraries](docs/LIBR5.md), [licensing](docs/LICENSING.md), and more. |
| `scripts/` | Build, image, virtual-machine and tracker scripts. |
| `tracker/` | Which open Haiku tickets R5 Operating System has fixed. The overview is [`tracker/STATUS.md`](tracker/STATUS.md). |
| `tools/r5-befs/` | A small read-only BeFS reader for Windows. |
| `LICENSES/` | The unmodified license texts. |

### Licensing

R5 Operating System is **multi-license**:

- Files that come from Haiku keep their original license and copyright, mostly MIT.
- New files that R5 owns are MIT, so other Haiku-based systems can use them (since 12 Nov 2026). The R5 artwork and brand files stay GPL-3.0-or-later.
- Libraries and public headers that applications link or include are MIT, so any program can use them: the R5 libraries (`libr5icons`, `libr5ui`, `libr5admin`, `libr5wifi`, `libr5bt`, `libr5game`, `libr5power`, `libr5doc`, `libr5spell`, `libr5security`, `libr5archive` and `libr5storage`, listed in [`docs/LIBR5.md`](docs/LIBR5.md)), the R5 GPU interface header and the R5 DRM library.
- Third-party components keep their own licenses. They are listed in [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md). Examples are the VirtualBox Guest Additions (GPL-3.0-only), the AMD firmware, Mesa and Skia (BSD-3-Clause).

The full policy is in [`docs/LICENSING.md`](docs/LICENSING.md). About R5 shows the licenses and credits on the system itself.

### Contributing

AI-assisted work is welcome here. It is held to the same bar as any other change: it has to build, boot and be tested before it counts as done. Before you start, read [`AGENTS.md`](AGENTS.md). It covers the development loop, the fixed parts of the system, versioning, and how to record changes.

- Pull requests target `main`.
- User-visible changes get a What's new entry in plain language. Technical details go in `CHANGELOG.md`.
- Use the name **R5 Operating System**, short **R5** (see "Name" in `AGENTS.md`). Do not use Haiku or BeOS names or logos on the image.

### Translations

R5's own programs are translated on [Weblate](https://hosted.weblate.org/projects/r5/). You can help there in your browser, without Git. Translations come back to this repository as pull requests. How the files work: [`docs/TRANSLATIONS.md`](docs/TRANSLATIONS.md).

### Versions

Releases will be called **R5 Operating System 2026.1**, **2026.2**, and so on; a new year starts again at `.1`. Development trees carry `-dev`, and About R5 shows the version together with an increasing build number. The sources for those are [`distro/VERSION`](distro/VERSION) and [`distro/BUILD`](distro/BUILD).

Haiku's own rules for R5 work: do not open pull requests against Haiku, and do not push to Haiku's servers. Haiku does not accept AI-generated or AI-modified contributions. Open Haiku bugs are tracked in [`tracker/`](tracker/) and as GitHub issues with the `haiku` label.
