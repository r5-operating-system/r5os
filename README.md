# R5 Operating System

**Same soul. Fresh pixels.**

If you ever used BeOS, you remember how fast it felt. Haiku kept that
alive. R5 takes Haiku and makes it a desktop you can live on today: it
looks modern, it shares nicely with the rest of the house, and your
graphics chip finally has something to do.

<p align="center"><img src="docs/screenshots/settings-game-controllers.png" alt="The R5 desktop with Settings open on Game controllers" width="800"></p>

## Try it first

Put R5 on a USB stick and start from it. The welcome screen asks one
question: try it, or install it. Trying changes nothing on your
computer, so look around as long as you like.

When you're ready, the installer takes a whole disk or the free space
next to Windows. It even tells you what's already on each disk before
you pick one. Windows stays where it is: press Space while R5 starts and
you can choose it.

## Yellow tabs. Modern everything.

The yellow tab is still there. Around it, windows now have soft shadows
and frosted glass, and they fade in and out, all drawn by the graphics
chip. Too much glass for your taste? There's a slider for that.

Pick light or dark, your own accent colour, and round or square corners.
The Deskbar can float as a glass bar, or stay exactly the way you know
it.

Got a second monitor? Plug it in over HDMI and drag it into place. Each
screen can have its own wallpaper, or one picture can stretch across
both.

The graphics chip and the second monitor work On Selected Hardware for
now. Everywhere else you get the same desktop, drawn by the processor.

## One Settings window

We got tired of hunting for the right preferences program, so Settings
is now one window with everything in it. Change something and you see
it straight away. Don't like it? Revert.

## A computer for the whole house

Everyone signs in to their own account with their own files. Switch
people without closing anything, and give visitors the Guest account:
whatever they do is gone when they log out.

You're the administrator, but not root. When a program wants to change
something for everyone, R5 asks first. In Terminal there's `sudo`, just
like on a Mac or on Linux.

## Writan

We wanted a word processor that feels at home on R5, so we wrote one.
Writan opens and saves Word and OpenDocument files, tracks changes,
takes comments, and checks your spelling in English, Dutch and French.
It even does equations. Type a/b, press Space, and there's your
fraction.

## Your files

Tracker had its biggest update in years. Icons stay tidy on a grid,
documents show a preview of their first page, and pressing Space gives
you a quick look at any file without opening it.

Archives open like a folder, whether it's a zip, a 7z or a rar. Pull out
the one file you need and leave the rest. USB sticks and SD cards are
yours to write to.

## Online

Wi-Fi is in Settings, with WPA3, and Wi-Fi 6 on MediaTek cards. R5 finds
the printers, AirPlay speakers and other computers on your network, and
opens the shared folders on a Windows PC. Printing works without
installing a driver.

Aomi is our own web browser, built on Servo. It's Experimental, so
WebPositive is still the default for now.

## Games and sound

Plug in a PlayStation, Xbox, Nintendo or 8BitDo controller, by cable or
Bluetooth. Settings shows a picture of your controller, and the buttons
light up as you press them. A DualSense rumbles, and its triggers push
back. We may have spent a little too long on that one.

Vulkan and OpenGL run on the graphics chip On Selected Hardware, without
a Linux kernel anywhere in sight. Musicians get low-latency audio,
MIDI 2.0, and a MIDI monitor that shows what your keyboard is sending.

## Fast where it counts

R5 is tuned for 64-bit AMD and Intel processors. It uses the newer
instructions when your processor has them, puts busy programs on the
fast cores and lets the rest sleep. You'll probably never notice, and
that's how it should be.

You need at least an Intel Nehalem or an AMD Bulldozer. R5 also runs in
VirtualBox and QEMU.

## Your Haiku apps still run

R5 keeps Haiku's programming interfaces, so your Haiku programs run as
they are. Developers will find R5's own kits next to them, explained in
the [R5Book](docs/r5book/).

## What's next

We're working on HiDPI scaling for sharp text on high-resolution
screens, a redesigned Deskbar, Bluetooth LE Audio, the laptop keys and
sleep, and support for more graphics chips, starting with Intel. None
of that is in the current build yet.

## Status

R5 is in development and there's no public release yet. The current
version is 2026.1-dev, build 10098, for 64-bit AMD and Intel PCs.

## R5 and Haiku

R5 is built on Haiku, but it's an independent project. It is not an
official Haiku distribution, and the Haiku Project does not endorse it.
See [`distro/DISCLAIMER.txt`](distro/DISCLAIMER.txt).

The name is a nod to BeOS R5. R5 is not BeOS, and it isn't a Haiku
release. Haiku and BeOS names and logos belong to their owners.

We bring in fixes from Haiku's source code all the time. R5 is built
with the help of AI tools, and the Haiku Project doesn't accept
contributions made that way, so R5's own changes stay in R5.

## Everything in R5 so far

The short version, for when you want the whole list:

- A welcome screen on the USB stick: try R5, or install it on a whole disk or next to Windows
- The desktop drawn on the graphics chip, with soft shadows, frosted glass and animations
- Themes: light or dark, your own accent colour, round or square corners
- A Deskbar that floats, or stays Classic
- Multi-monitor, with a wallpaper per screen or one across all of them
- Settings in one window, with About R5 and What's new inside
- Pages for Display, Theme, Appearance, Wallpaper, Desktop and Deskbar, Power, Wi-Fi, Network, Bluetooth, Printers, Notifications, Game controllers and more
- User accounts, a sign-in screen, screen lock and private home folders
- Fast user switching, a Guest account and a Shared folder
- The administrator is not root, `sudo` in Terminal, and a password reset in Safe mode
- Writan, our word processor, for Word and OpenDocument files
- Track changes, comments, spelling in English, Dutch and French, and equations in Writan
- A new Tracker with a grid, previews and a quick look on Space
- Archives (zip, tar, 7z, rar and cab) that open like a folder
- USB sticks and exFAT cards you can write to, and Realtek SD card readers
- Aomi, our own web browser on Servo (Experimental)
- Wi-Fi with WPA3, and Wi-Fi 6 on MediaTek MT7921 and MT7922 cards
- IPv6, your own DNS servers, and finding computers and printers on your network
- Shared folders on Windows computers
- AirPrint and IPP printing without a driver, and Save as PDF
- Music on AirPlay 1 speakers
- PlayStation, Xbox, Nintendo and 8BitDo controllers over USB and Bluetooth, with rumble
- Vulkan and OpenGL on the graphics chip, and Vulkan for SDL games
- Steadier USB audio, HDMI and surround sound, and low-latency modes
- MIDI 2.0 and MIDI Monitor
- Device Manager, showing every device and its driver
- Notifications on a new card that follows your theme
- Tuning for modern AMD and Intel processors, and microcode updates at every start
- VirtualBox Guest Additions built in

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
