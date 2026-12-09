<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
<!-- draft: not yet approved by the owner. scripts/publish-release.py refuses a draft until this line is gone. -->
<!-- The first release shows this text under "What's in R5" instead of What's new: someone who downloads R5 for the first time needs the whole picture, not the last build. Built from What's new (builds 10001 to 10099) and the merged pull requests, with doubles taken out. Only what works in the release build goes in. -->
R5 is a desktop operating system built on Haiku, which itself carries on BeOS. Haiku programs run on R5 as they are. On top of that, R5 adds accounts for more than one person, a new look, one Settings window, an installer and a lot of new hardware support.

### Start and install

- Start R5 from a USB stick and choose Try R5 to look around, or Install R5 to put it on a disk. Your language and keyboard are at the top right.
- The installer uses a whole disk or the free space on one, shows what's already on each disk (Windows, Linux), and sets up your account while it copies.
- With Windows on the same computer, press Space or Esc while R5 starts and pick Windows from the menu.

### People and accounts

- A Sign in screen, and an account for everyone who uses the computer, each with a private home folder.
- Switch to another person without closing anyone's programs. Lock the screen when you walk away.
- A Guest account that is wiped when the guest logs out, and a Shared folder on the desktop for files you want to pass around.
- Your account is an administrator, not root. R5 asks before a program changes your computer, and `sudo` works in Terminal.

### A new look

- Themes in Settings: light or dark, an accent colour, and windows, controls and the Deskbar to mix as you like.
- Windows with rounded corners and soft shadows, frosted glass, and a Deskbar that can float as a rounded bar. The classic look is one click away.
- Notifications on a calm card, in the same style.

### One Settings window

- Every setting in one window, with search: Display, Wallpaper, Theme, Appearance, Notifications, Power, Wi-Fi, Network, Bluetooth, Game controllers and more.
- Multi-monitor: arrange your screens by dragging them, and give each one its own wallpaper (On Selected Hardware).
- About R5, What's new and the licences are part of Settings too.

### Files

- A much faster Tracker: icons on a grid, previews of documents and PDFs, a quick look with Space, folder sizes and renaming a batch of files at once.
- Zip, tar, 7z, rar and cab archives open like a folder.
- USB sticks, SD cards and exFAT drives you can write to, and Windows drives with the newest NTFS code.
- Network shares, mounted from Tracker.

### Programs

- Writan, R5's own word processor. It opens and saves Word and OpenDocument files, with track changes, comments, equations, pictures that text flows around, and spelling in English, Dutch and French.
- Aomi, a new web browser, as an experimental option next to WebPositive.
- Device Manager, to see every device in your computer and its driver.
- Save as PDF keeps the fonts on the page.

### Hardware

- Wi-Fi with a list of networks in Settings. MediaTek MT7921 and MT7922 cards get a driver, Bluetooth included.
- Bluetooth mice, keyboards, game controllers, headphones and speakers, with their battery level in the Deskbar.
- Game controllers from PlayStation, Xbox, Nintendo and 8BitDo, with a picture of your own model in Settings.
- USB sound cards, MIDI 2.0 devices, Realtek SD card readers, and AirPlay speakers on your network.
- Printers that speak AirPrint or IPP.
- On Selected Hardware the graphics chip draws the desktop and Vulkan and OpenGL programs. Everywhere else the processor does it.
- A Power page for the battery, the processor profile, the screen brightness and what the lid does.
