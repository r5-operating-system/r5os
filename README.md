# R5 Operating System

**Same soul. Fresh pixels.**

R5 is an independent desktop operating system for 64-bit PCs. It's based on [Haiku](https://www.haiku-os.org/) and runs Haiku apps.

<p align="center"><a href="https://www.r5os.org/"><picture><source media="(prefers-color-scheme: dark)" srcset="docs/screenshots/desktop-dark.png"><img src="docs/screenshots/desktop-light.png" alt="The R5 desktop with Settings and a Tracker window" width="800"></picture></a></p>

Learn more at [r5os.org](https://www.r5os.org/), or go straight to the [screenshots](https://www.r5os.org/screenshots/), [what's new](https://www.r5os.org/whats-new/) or the [download](https://www.r5os.org/download/).

## Features

- **Themes:** Choose light or dark, an accent color, and square or round corners.
- **Settings:** Change all your settings in one window.
- **User accounts:** Each person signs in to their own desktop and files. You can also turn on a guest account.
- **Writan:** Create and edit Word and OpenDocument files.
- **Tracker:** Preview a file by pressing Space, and open zip files like folders.
- **Aomi:** Browse the web with R5's own browser (experimental).
- **Appsolutely:** Install apps and games from the R5 app store.
- **Media:** Set the volume of each app and connect your audio devices.
- **Game controllers:** Use PlayStation, Xbox, Nintendo and 8BitDo controllers over USB or Bluetooth.
- **Graphics:** The desktop and games use hardware acceleration On Selected Hardware. AMD is supported today, and Intel support is in development.

Some of these features aren't in Alpha 1 yet. They'll be available in the next alpha.

## Get started

1. [Download R5 2026.1 Alpha 1](https://www.r5os.org/download/) and put it on a USB stick.
2. Start your PC from the USB stick.
3. Choose whether you want to try R5 or install it. Trying R5 doesn't change anything on your PC.

Alpha 1 is an early version and can contain errors. Back up your files before you install it.

## Build R5

You need Linux, or Windows with WSL and Ubuntu. Keep the source on the Linux file system, not under `/mnt/c`.

1. Install the build tools:

   ```bash
   sudo apt update
   sudo apt install git nasm autoconf automake texinfo flex bison gawk \
     build-essential unzip wget zip xorriso mtools python3 \
     zlib1g-dev libzstd-dev
   ```

2. Get the source code and install `jam`:

   ```bash
   git clone https://github.com/r5-operating-system/r5os.git ~/Projects/R5OS
   cd ~/Projects/R5OS
   git clone https://review.haiku-os.org/buildtools
   make -C buildtools/jam
   (cd buildtools/jam && ./jam0 -sBINDIR="$HOME/bin" install)
   export PATH="$HOME/bin:$PATH"
   ```

3. Build an image:

   ```bash
   ./scripts/build-image.sh r5-anyboot
   ```

You'll find the image in `haiku/generated.x86_64/`. Choose the type of image that you need:

| Image | Use it for |
|---|---|
| `r5-anyboot` | A USB stick or DVD |
| `r5-raw` | QEMU, or a disk for VirtualBox |
| `r5-vmware` | VMware |

To run R5 in a virtual machine, and to find your way in the source code, see [Working on R5](docs/DEVELOPING.md).

## Icons

You can use the R5 icons in your own projects. They're in the [`icons`](icons/) folder as HVIF and SVG files, under the MIT license. You can also find some of them on [HVIF Store](https://hvif-store.art/), in the "R5 OS Icons" collection.

<p align="center"><a href="icons/"><img src="icons/overview.png" alt="Overview of the R5 icons" width="800"></a></p>

## Contribute

- [Report a problem](https://github.com/r5-operating-system/r5os/issues)
- [Help translate R5](https://hosted.weblate.org/projects/r5/)
- [Contribute code](CONTRIBUTING.md)
- [Develop apps for R5](docs/r5book/)

This project has a [code of conduct](CODE_OF_CONDUCT.md).

## R5 and Haiku

R5 is not an official Haiku distribution and is not endorsed by the Haiku Project. R5 is also not BeOS. Haiku and BeOS names and logos belong to their owners. For more information, see the [disclaimer](distro/DISCLAIMER.txt).

R5 is developed with the help of AI tools. The Haiku Project doesn't accept contributions made that way, so changes made for R5 stay in R5.

## License

New R5 code is available under the MIT license. Code from Haiku and other projects keeps its own license, and the R5 logo and artwork are GPL-3.0-or-later, except the icons, which are MIT. For more information, see [Licensing](docs/LICENSING.md) and [Third-party notices](THIRD_PARTY_NOTICES.md).
