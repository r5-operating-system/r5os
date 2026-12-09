<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
<!-- The first release shows this text under "What's in R5" instead of What's new: someone who downloads R5 for the first time needs the whole picture, not the last build. Built from What's new (builds 10001 to 10099) and the merged pull requests, with doubles taken out. Only what works in the release build goes in. -->
<!-- draft: not yet approved by the owner. scripts/publish-release.py refuses a draft until this line is gone. -->
R5 is a desktop operating system built on Haiku, which itself carries on BeOS. Haiku programs run on R5 as they are. Underneath, a lot has changed.

### The big things

**A desktop drawn by the graphics chip.** Every window gets its own picture, and the graphics chip puts them together on the screen. That's what gives R5 its soft shadows, frosted glass and smooth animations, and moving a window no longer makes the windows behind it draw themselves again. Vulkan and OpenGL programs draw on the graphics chip as well, several times faster than before. On Selected Hardware the chip does all of this; on other computers and in a virtual machine the same desktop is drawn by the processor.

**Made for more than one person.** R5 is multi-user now. Everyone gets their own account, password and private home folder, and you switch between people without closing anyone's programs. Your own account is an administrator, not the all-powerful root: R5 asks before a program changes your computer, and `sudo` works in Terminal. There's a Guest account that is wiped at log out, and a Shared folder for everyone.

**Faster on today's PCs.** R5 is 64-bit and tuned for modern AMD and Intel processors. It knows which threads share a core, sends busy programs to the fast cores first, lets an idle processor sleep deeper, and loads the latest processor fixes from AMD or Intel at every start. Starting up, opening programs and copying files are quicker, and R5 stays just as quick after a whole day of use. When memory runs out, R5 closes one program instead of the whole system.

**Its own installer.** Start R5 from a USB stick, try it without touching your computer, and install it when you like it. The installer shows what's already on each disk, sets up your account while it copies, and puts R5 in your computer's start menu. Windows stays one key press away.

### A new look

- Themes in Settings: light or dark, an accent colour, and windows, controls and the Deskbar to mix as you like.
- Windows with rounded corners, and a Deskbar that can float as a rounded glass bar. The classic look is one click away.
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
- A Power page for the battery, the processor profile, the screen brightness and what the lid does.
