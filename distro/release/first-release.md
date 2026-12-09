<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
<!-- The first release notes are this text (the owner's, 9 Dec 2026), then "Make a USB stick" from intro.md and the checksums; known-limits.md is left out because this text has its own. -->
<!-- draft: not yet approved by the owner. scripts/publish-release.py refuses a draft until this line is gone. -->
# R5 Operating System — Alpha 1

**A new beginning. A familiar feeling. A whole lot more.**

Welcome to the first Alpha release of R5 Operating System!

R5 is built on the foundations of Haiku, with a clear goal: to bring the simplicity, responsiveness and distinctive desktop experience of classic personal computing into a more capable, modern operating system.

Alpha 1 represents a major milestone in that journey. What started as an effort to build upon a familiar desktop has grown into a much broader operating system, with its own desktop experience, account management, networking improvements, applications, system tools and hardware support.

There is still plenty of work ahead, but we're excited to share just how far R5 has come.

## ✨ A fresh desktop experience

R5 introduces a refreshed desktop that combines the familiar simplicity of its foundations with a more modern appearance.

- A redesigned Deskbar with modern and classic appearance options.
- Light and dark themes, customizable accent colours and window styles.
- Rounded windows, subtle shadows, frosted glass and visual effects.
- A redesigned Settings application that brings system preferences together in one place.
- Improved notifications with support for themes, animations and configurable positioning.
- Updated icons, visual elements and interface consistency throughout the system.
- Multi-monitor support, including individual wallpapers and extended desktop layouts.

The goal is simple: make R5 feel like one coherent operating system, rather than a collection of separate tools.

## 👥 Accounts and user management

R5 takes a different approach to user accounts and system privileges.

- A dedicated sign-in experience.
- Individual user accounts with private home directories.
- Administrator privileges separated from everyday application use.
- Password-protected accounts and improved password storage.
- User-specific settings and personal environments.
- Shared folders for exchanging files between users.
- Improved permission handling for removable storage.
- Administrative authentication when system-wide changes are required.

These changes establish a safer foundation for computers used by more than one person.

## 📝 Writan — Your documents, your way

Meet Writan, R5's own word processor.

Writan has grown into a capable document editor, with support for everyday writing as well as more advanced document workflows.

Highlights include:

- Microsoft Word and OpenDocument support.
- Text formatting, styles, lists and tables.
- Images, page layouts, headers and footers.
- Footnotes and automatic tables of contents.
- Spell checking in English, Dutch and French.
- Automatic hyphenation and text corrections.
- Mathematical equations and symbols.
- Track Changes and document comments.
- Improved handling of complex documents.
- Safer saving to help protect your work.
- Improved compatibility when opening and saving existing documents.

Writan is designed to make document editing feel natural on R5, while remaining compatible with formats people already use.

## 🌐 Networking and connectivity

Networking has received extensive attention throughout R5's development.

- Wi-Fi connectivity and remembered networks.
- IPv6 support, including automatic address configuration.
- Improved network address detection and handling.
- AirPrint and IPP network printing.
- AirPlay audio output.
- Bluetooth support.
- Network discovery and connectivity improvements.
- Better handling of USB and removable storage.
- Improved network reliability and error handling.

R5 also includes a number of improvements to the underlying network components, helping applications communicate more reliably.

## 🔊 Audio and multimedia

Sound has received significant improvements, both in quality and flexibility.

- Improved audio resampling.
- Better handling of audio mixer delays.
- Configurable audio latency profiles.
- USB audio channel layouts, including stereo, 4.0, 5.1 and 7.1.
- Clear HDMI audio device identification.
- Virtual surround sound for headphones.
- Improved MIDI handling and finer controller values.
- MIDI 2.0 support.

These changes provide a stronger foundation for multimedia applications and creative workflows.

## 🖥️ Graphics and hardware support

R5 continues to expand its hardware capabilities.

- Improved graphics subsystem integration.
- Mesa OpenGL support.
- Vulkan support through Lavapipe.
- Initial AMD graphics driver improvements.
- Improved display configuration.
- Multi-monitor desktop support.
- Better controller detection and configuration.
- Improved Realtek SD card reader support.
- Updated AMD and Intel processor microcode.

Hardware support remains a work in progress. Graphics acceleration is not yet generally available, and some graphics functionality currently relies on software rendering.

## 📁 Tracker and file management

File management has received a substantial overhaul.

- Improved file browsing and navigation.
- Grid-aligned desktop icons.
- Document and PDF previews.
- Quick file previews using the Space key.
- Improved archive handling, including TAR, 7z, RAR and CAB.
- Support for creating 7z and TAR archives.
- Batch file renaming.
- Folder size information.
- Improved handling of large directories.
- Better removable storage support.
- Numerous stability and crash fixes.

Everyday file operations should feel more predictable and efficient.

## 🌍 Aomi — A new way to browse

R5 introduces Aomi, a new web browser built specifically for the operating system.

Aomi features a clean, compact interface and integrates with the R5 desktop experience.

The experimental version also introduces the Servo web engine, offering a foundation for more modern web compatibility.

WebPositive remains available as the default browser while Aomi continues to develop.

## ⚙️ System performance and reliability

A considerable amount of development has taken place beneath the desktop.

- System-wide performance optimizations.
- Faster startup and application launch times.
- Improvements to file copying and storage operations.
- Better memory and resource handling.
- Improvements to filesystem stability.
- Updated NTFS support.
- Improved FAT and exFAT handling.
- Better error handling across system components.
- Numerous crash fixes and stability improvements.

The focus has been on making R5 more dependable without losing the responsive desktop experience that makes it special.

## 🔐 Security and system protection

Security is an ongoing priority for R5.

The development of Alpha 1 includes improvements to account isolation, permissions, network handling and system-level protection.

Additional security work planned for Alpha 1 includes:

- Stronger protection against untrusted network input.
- Improved Bluetooth and AirPlay input validation.
- Better protection of kernel memory boundaries.
- Safer driver interactions with user-space applications.
- Improved administrator authentication.
- Better protection against unsafe installer and recovery operations.
- Safer handling of files and privileged system processes.

## 📦 Installation and system recovery

R5 has made significant progress towards becoming easier to install and maintain.

- A dedicated welcome experience when booting from USB.
- Options to try R5 without installing it.
- A graphical installation workflow.
- Installation using an entire disk or available free space.
- Account creation during installation.
- Improved detection of existing operating systems.
- Better boot configuration on supported systems.
- A dedicated recovery environment.

Further installer and recovery safeguards are planned for Alpha 1, including additional checks to prevent accidental disk erasure and unsafe recovery operations.

## 📬 More applications on the way

The R5 application ecosystem continues to grow.

One of the planned additions is Sendan, a new mail application.

Its initial release is intended to provide:

- Multiple mail accounts.
- Folder and mailbox navigation.
- Unread and saved queries.
- Conversation grouping.
- Message previews and attachments.
- Message flagging and organization.

Sendan is an early addition to the application ecosystem, with further functionality planned for future development.

## 🛠️ Under the hood

Alongside the visible improvements, R5 has received extensive internal development.

This includes work on shared libraries, desktop components, application interfaces, system services, drivers, build tooling and documentation.

The project is also continuing to improve its update infrastructure, version management, system packaging and release distribution.

These foundations are important for making future R5 releases easier to maintain and expand.

## Known limitations

R5 Alpha 1 is an early release, and some features are still under development.

- General-purpose GPU acceleration is not yet available.
- Some graphics functionality relies on software rendering.
- Hardware support varies between computers.
- The Servo-based Aomi browser is experimental.
- Sleep, display backlight and HiDPI support remain limited on some hardware.
- Only one graphical user session is available at a time.
- Web compatibility is still a work in progress.
- Some applications and system components are still being developed.

These limitations are part of the reason this release is called Alpha.

## What's next?

Alpha 1 is an important foundation, not the finish line.

Our focus remains on improving hardware compatibility, strengthening system security, expanding the application ecosystem and polishing the everyday desktop experience.

We want R5 to become an operating system that feels familiar, works reliably and gives users a reason to enjoy their desktop again.

Thank you for following the development of R5 Operating System.

Welcome to Alpha 1.

Welcome to R5.
