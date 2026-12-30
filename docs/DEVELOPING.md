# Working on R5

This page is for people who change R5. The [README](../README.md#build-r5) explains how to build it.
Haiku's own list of what a build needs is in [`haiku/ReadMe.Compiling.md`](../haiku/ReadMe.Compiling.md).
If you want to send a change, read [`CONTRIBUTING.md`](../CONTRIBUTING.md) first.

## Running it

The [latest release](https://github.com/r5-operating-system/r5os/releases/latest) has a ready-made USB image. If you build R5 yourself, you can:

- **Run it in VirtualBox.** Use [`scripts/run-vbox-r5.ps1`](../scripts/run-vbox-r5.ps1) on Windows, and see [`docs/vbox.md`](vbox.md). With a bridged network adapter this is the way to test real home-network features such as IPv6 and printer discovery.
- **Run it in QEMU.** Use [`scripts/run-qemu-r5.sh`](../scripts/run-qemu-r5.sh). QEMU's default user-mode network is not a real home network.
- **Boot it from USB.** Build the `r5-anyboot` image and write it to a USB stick. Check the target disk twice before writing.

## How the repository is organized

| Path | What it holds |
|---|---|
| `distro/` | Everything R5 Operating System adds or changes: version, What's new, artwork, apps, drivers and system components. These files are copied into the Haiku tree at build time. |
| `haiku/` | The Haiku source tree that R5 Operating System builds on. |
| `docs/r5book/` | The R5Book, a developer guide in the style of the Be Book. |
| `docs/` | Design notes and contracts: [roadmap](ROADMAP.md), [graphics](GRAPHICS.md), [multi-user](MULTIUSER.md), [Settings](SETTINGS.md), [icons](ICONS.md), [shared libraries](LIBR5.md), [licensing](LICENSING.md), and more. |
| `scripts/` | Build, image, virtual-machine and tracker scripts. |
| `tracker/` | Which open Haiku tickets R5 Operating System has fixed. The overview is [`tracker/STATUS.md`](../tracker/STATUS.md). |
| `tools/r5-befs/` | A small read-only BeFS reader for Windows. |
| `LICENSES/` | The unmodified license texts. |

## Licensing

R5 Operating System is **multi-license**:

- Files that come from Haiku keep their original license and copyright, mostly MIT.
- New files that R5 owns are MIT, so other Haiku-based systems can use them (since 12 Nov 2026). The R5 artwork and brand files stay GPL-3.0-or-later.
- Libraries and public headers that applications link or include are MIT, so any program can use them: the R5 libraries (`libr5icons`, `libr5ui`, `libr5admin`, `libr5wifi`, `libr5bt`, `libr5game`, `libr5power`, `libr5doc`, `libr5spell`, `libr5security`, `libr5archive`, `libr5storage`, `libr5media`, `libr5graphics`, `libr5online`, `libr5update` and `libr5networksettings`, listed in [`docs/LIBR5.md`](LIBR5.md)), the R5 GPU interface header and the R5 DRM library.
- Third-party components keep their own licenses. They are listed in [`THIRD_PARTY_NOTICES.md`](../THIRD_PARTY_NOTICES.md). Examples are the VirtualBox Guest Additions (GPL-3.0-only), the AMD firmware, Mesa and Skia (BSD-3-Clause).

The full policy is in [`docs/LICENSING.md`](LICENSING.md). About R5 shows the licenses and credits on the system itself.

## Contributing

AI-assisted work is welcome here. It is held to the same bar as any other change: it has to build, boot and be tested before it counts as done. Before you start, read [`AGENTS.md`](../AGENTS.md). It covers the development loop, the fixed parts of the system, versioning, and how to record changes.

- Pull requests target `main`.
- Everyone who takes part, in issues, pull requests, reviews or translations, follows the [code of conduct](../CODE_OF_CONDUCT.md).
- User-visible changes get a What's new entry in plain language. Technical details go in `CHANGELOG.md`.
- Use the name **R5 Operating System**, short **R5** (see "Name" in `AGENTS.md`). Do not use Haiku or BeOS names or logos on the image.

## Translations

R5's own programs are translated on [Weblate](https://hosted.weblate.org/projects/r5/). You can help there in your browser, without Git. Translations come back to this repository as pull requests. How the files work: [`docs/TRANSLATIONS.md`](TRANSLATIONS.md).

## Versions

Releases are called **R5 Operating System 2026.1**, **2026.2**, and so on; a new year starts again at `.1`. An alpha has its number in the version, such as `2026.1-alpha1`, and other development versions carry `-dev`. About R5 shows the version together with an increasing build number. The sources for those are [`distro/VERSION`](../distro/VERSION) and [`distro/BUILD`](../distro/BUILD).

Haiku's own rules for R5 work: do not open pull requests against Haiku, and do not push to Haiku's servers. Haiku does not accept AI-generated or AI-modified contributions. Open Haiku bugs are tracked in [`tracker/`](../tracker/) and as GitHub issues with the `haiku` label.
