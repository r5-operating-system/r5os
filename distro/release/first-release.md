<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
<!-- The first release notes are this text (the owner's, 9 Dec 2026), then "Make a USB stick" from intro.md and the checksums; known-limits.md is left out because this text has its own. -->
# R5 Operating System Alpha 1

**A new beginning, a familiar feeling, and a whole lot more.**

Welcome to the first alpha of R5 Operating System!

R5 is built on Haiku. We want the simple, quick desktop that classic personal computers had, on a modern operating system.

What started as a few improvements to a familiar desktop has grown into much more: a new graphics architecture, a redesigned desktop, accounts for everyone who uses the computer, better networking, new programs, system tools and support for more hardware. There's still plenty to do, but we're excited to show you how far R5 has come.

## 🎨 A completely new graphics architecture

This is one of the biggest changes in R5. The desktop and every window are now drawn by Skia, the graphics engine Google uses in Chrome and Android.

### The desktop on Skia

- On a supported graphics chip, Skia draws on the GPU.
- Without one, Skia draws on the processor, so every computer gets the same desktop.
- One engine draws everything, so the whole desktop looks the same everywhere.
- Skia brings modern drawing, and room for richer effects and animations later on.

This goes deeper than a new coat of paint: the part of R5 that puts every pixel on the screen has been replaced.

### Vulkan on the GPU, with RADV

R5 runs hardware-accelerated Vulkan with Mesa's RADV driver, built right into R5. There's no Linux kernel underneath and no Linux system running in the background. RADV talks to R5's own drivers.

- Mesa's RADV Vulkan driver, part of R5 itself.
- Vulkan on the GPU with supported AMD graphics.
- No Linux kernel, loaded or required.
- No Linux system running underneath R5.
- RADV works through R5's own graphics and driver interface.
- Lavapipe, a Vulkan driver that runs on the processor, for every other computer.

We're especially proud of this one. It shows that a modern GPU and hardware Vulkan can come to R5 directly, without borrowing a Linux kernel.

### Beyond AMD

AMD is where we started, not where we stop. R5's graphics interface is made so other vendors can follow.

- **AMD:** Vulkan on the GPU with RADV, available now on supported hardware.
- **Intel:** next on the list, for graphics and Vulkan.
- **NVIDIA:** a goal for later.

The aim is GPU-accelerated graphics on chips from more than one vendor, without a Linux kernel. Together with Skia, that gives R5 a graphics stack of its own. We're not adapting a Linux graphics environment; we're building graphics into R5 itself.

## 🖥️ A refreshed desktop

The desktop keeps the simplicity you know and gets a more modern look.

- A redesigned Deskbar, in a modern or a classic style.
- Light and dark themes.
- Your own accent colour and window style.
- Rounded windows, soft shadows, frosted glass and other effects.
- A redesigned Settings app with every preference in one place.
- Notifications that follow your theme, with animations, in the corner you choose.
- New icons and details all over the system.
- Multi-monitor, with a wallpaper per screen or one picture across all of them.

We want R5 to feel like one operating system, not a set of separate tools.

## 👥 Accounts and user management

R5 is now multi-user.

- A sign-in screen.
- An account for every person, with a private home folder.
- Administrator rights kept apart from the programs you use every day.
- A password on every account, stored more securely.
- Your own settings and your own desktop.
- A Shared folder for passing files to each other.
- USB sticks and cards belong to whoever is signed in.
- R5 asks for an administrator before a change to the whole system.

That makes R5 a lot safer on a computer that more than one person uses.

## 📝 Writan, your documents your way

Meet Writan, R5's own word processor. It has grown from a simple editor into one that handles everyday letters as well as long, complex documents.

- Microsoft Word and OpenDocument files.
- Formatting, styles, lists and tables.
- Pictures, page layout, headers and footers.
- Footnotes and an automatic table of contents.
- Spelling in English, Dutch and French.
- Hyphenation and AutoCorrect.
- Equations and symbols.
- Track changes and comments.
- Complex documents open better.
- Careful saving, so a crash can't cost you your work.
- Files you open and save again keep more of what's in them.

Writing should feel at home on R5, in the formats people already use.

## 🌐 Networking

Networking got a lot of attention while we built R5.

- Wi-Fi, with networks R5 remembers.
- IPv6, set up automatically.
- Getting a network address works more reliably.
- Printing over the network with AirPrint and IPP.
- Sound to AirPlay speakers.
- Bluetooth.
- Finding other devices on your network.
- Better handling of USB and removable storage.
- Fewer dropped connections and clearer errors.

The network parts underneath got work too, so programs get their data more reliably.

## 🔊 Sound and music

Sound got better in quality and in what you can set.

- Cleaner resampling.
- No more lingering delay in the mixer.
- Latency profiles for music work.
- Channel layouts for USB sound: stereo, 4.0, 5.1 and 7.1.
- HDMI outputs are called HDMI.
- Virtual surround in headphones.
- Better MIDI, with finer controller values.
- MIDI 2.0.

If you make music or work with sound, R5 is a better place for it now.

## 📁 Tracker and files

Tracker, R5's file manager, got its biggest update in a long time.

- Easier browsing and navigation.
- Desktop icons line up on a grid.
- Previews of documents and PDFs.
- A quick look at any file with the Space key.
- TAR, 7z, RAR and CAB archives open like a folder.
- Make 7z and TAR archives.
- Rename a batch of files at once.
- See how big a folder is.
- Folders with thousands of files stay quick.
- Better support for USB sticks and cards.
- A long list of crashes fixed.

## 🌍 Aomi, a new way to browse

Aomi is a new web browser made for R5. It has a clean, compact window and fits right in on the R5 desktop.

The experimental version runs on the Servo web engine, a base for better support of modern websites. WebPositive stays the default browser while Aomi grows up.

## ⚙️ Speed and reliability

A lot happened under the desktop.

- Faster across the whole system.
- Quicker start-up, and programs open faster.
- Copying and saving files takes less time.
- Better use of memory.
- File systems are more stable.
- Newer NTFS support.
- Better FAT and exFAT support.
- Clearer errors throughout the system.
- Many crashes fixed.

R5 should be more dependable now, and just as quick as you'd want it to be.

## 🔐 Security

Security keeps getting attention in R5. For Alpha 1 we worked on keeping accounts apart, on permissions, on network handling and on protection inside the system:

- Untrusted data from the network is checked more strictly.
- Bluetooth and AirPlay check what they receive.
- Kernel memory is better protected.
- Drivers deal with programs more safely.
- Administrator sign-in is stronger.
- The installer and recovery guard against unsafe steps.
- Files and system services with extra rights are handled more safely.

## 📦 Installing and recovery

R5 is much easier to install and look after now.

- A welcome screen when you start from a USB stick.
- Try R5 without installing it.
- An installer that walks you through every step.
- Install on a whole disk, or in free space or an empty partition.
- Installing next to Windows, where R5 makes room for itself, is planned. Until then, shrink your Windows drive in Windows' own Disk Management first, and install R5 in the free space.
- Create your account while R5 installs.
- R5 recognises systems that are already on a disk.
- Better start-up settings on supported computers.
<!-- check: the lead has not tested Recovery yet (9 Dec 2026). Remove the next line before the draft if the Alpha 1 stick does not confirm it. -->
- A separate recovery system.

## 📬 More programs on the way

There's more coming. One of the next programs is Sendan, a new mail app. The first version will have:

- More than one mail account.
- Folders and mailboxes.
- Unread mail and saved searches.
- Conversations grouped together.
- Previews and attachments.
- Flags, to keep your mail organised.

Sendan is just getting started, and more will follow.

## 🛠️ Under the hood

Besides everything you can see, a lot happened inside: shared libraries, desktop parts, programming interfaces, system services, drivers, the build tools and the documentation. We're also working on updates, version numbers, packages and how releases reach you, so the next releases are easier to build and get to you.

## Known limitations

Alpha 1 is an early release, and some things are still being built.

- Whether the GPU is used depends on your hardware and its driver.
- Supported AMD graphics run Vulkan on the GPU with RADV.
- On other computers, Lavapipe runs Vulkan on the processor.
- The Skia desktop can always be drawn on the processor.
- Intel and NVIDIA graphics are still to come.
- Hardware support differs from computer to computer.
- Aomi on Servo is experimental.
- Sleep, screen brightness and HiDPI are limited on some hardware.
- Only one person's desktop is on the screen at a time.
- R5 can't update itself online yet. For a newer version, download the next release.
- Not every website works yet.
- Some programs and parts of the system are still being built.

That's why it's called an alpha.

## What's next?

Alpha 1 is a foundation, not the finish line. Next we'll work on more hardware, graphics on more GPU vendors, security, more programs, and polish all over the desktop.

We want R5 to feel familiar, to work reliably, and to make you enjoy your desktop again.

Thank you for following R5 Operating System. Welcome to Alpha 1, and welcome to R5.
