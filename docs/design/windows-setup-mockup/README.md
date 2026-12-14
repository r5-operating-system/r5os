<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# R5 Setup for Windows: mockup

`windows-setup.html` shows every screen of R5 Setup for Windows (`docs/design/WINDOWS-SETUP.md`, section 9). Open it from this folder in a browser; the buttons at the top switch screens, the line under them says what the screen shows.

The pebble is the generator's PNG from `distro/artwork/brand-kit/` at the size it is shown (64 px in the header, 128 px while installing, 22 px in the taskbar), never scaled (S8). Opened outside the repository, the pebble does not load.

Screens: Welcome; Check your PC (Secure Boot on, all fine, BitLocker on, still decrypting); Make room; Account; Check and install with its confirmation; Installing; Failed; Restart; no start entry; after a power cut; Remove R5 with its confirmation.

Texts are drafts until the owner approves them. Once approved, this mockup is the specification, as `docs/design/installer-mockup/` is for the installer.
