<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
<!-- The first release shows this text under "What's in R5" instead of What's new: someone who downloads R5 for the first time needs the whole picture, not the last build. Built from What's new (builds 10001 to 10099) and the merged pull requests, with doubles taken out. Only what works in the release build goes in. -->
<!-- draft: not yet approved by the owner. scripts/publish-release.py refuses a draft until this line is gone. -->
Welcome to the first alpha of R5 Operating System.

R5 is built on Haiku, and Haiku programs run on it as they are. We started out wanting a few things Haiku didn't have yet. It grew from there: R5 now has its own look, accounts for everyone who uses the computer, its own installer, a word processor, a new browser, and a lot of work on drivers and speed. There's plenty left to do, but we're proud of how far it has come, and we'd like you to try it.

### The desktop

The desktop is now drawn by the graphics chip. Every window gets its own picture, and the chip puts them together on the screen. That's where the soft shadows, the frosted glass and the animations come from, and moving a window no longer makes the windows behind it draw themselves again. On Selected Hardware the chip does all of this. On other computers, and in a virtual machine, the processor draws the same desktop.

- Themes in Settings: light or dark, an accent colour, and your own mix of windows, controls and Deskbar.
- Windows with rounded corners, and a Deskbar that can float as a rounded glass bar. The classic look is one click away.
- One Settings window for everything, with search. About R5 and What's new live there too.
- Notifications on a calm card that follows your theme, in the corner of the screen you choose.
- Multi-monitor: drag your screens into place, and give each one its own wallpaper or stretch one picture across all of them (On Selected Hardware).

### More than one person

R5 is multi-user. Everyone who uses the computer signs in to their own account, with a password and a private home folder. You can switch to another person without closing anyone's programs, and lock the screen when you walk away.

- Your account is an administrator, but not root. R5 asks before a program changes the system, and `sudo` works in Terminal.
- A Guest account that is wiped when the guest logs out.
- A Shared folder on the desktop for passing files to each other.
- A USB stick belongs to whoever is signed in when it's plugged in.

### Its own installer

Start R5 from a USB stick and a welcome screen asks what you'd like to do. Try R5 lets you look around without changing anything on your computer. Install R5 puts it on a disk.

- The installer uses a whole disk or the free space on one, and tells you what's already on each disk, like Windows or Linux.
- It sets up your account while it copies.
- R5 adds itself to your computer's start menu. With Windows on the same computer, press Space or Esc while R5 starts and pick Windows.

### Faster on today's PCs

R5 is 64-bit and tuned for modern AMD and Intel processors. It knows which threads share a core, sends busy programs to the fast cores first, and lets an idle processor sleep deeper, which saves battery. At every start it loads the latest processor fixes from AMD or Intel.

Starting up, opening programs and copying files are quicker, and R5 stays just as fast after a whole day of use. When memory runs out, R5 closes one program instead of taking the whole system down.

### Writan

Writan is R5's own word processor. It opens and saves Word and OpenDocument files, and it tries hard not to lose anything it can't show yet.

- Styles, lists, tables, pictures that text flows around, headers and footers, footnotes and a table of contents.
- Track changes and comments, for working on a text together.
- Equations: type a/b and press Space, and it becomes a fraction.
- Spelling as you type in English, Dutch and French, hyphenation, and AutoCorrect with the right quotes for your language.
- Careful saving: Writan writes the new version next to your file before it swaps them, so a crash can't leave you with half a document.

### Files

Tracker got its biggest update in a long time.

- Icons line up on a grid. Documents and PDFs show a preview, and Space gives you a quick look at any file.
- Folder sizes, and renaming a batch of files at once.
- Zip, tar, 7z, rar and cab archives open like a folder. Compress can make 7z and tar files too.
- You can write to USB sticks, SD cards and exFAT drives. Windows drives use the newest NTFS code.
- Network shares, mounted from Tracker.

### Network, Bluetooth and sound

- Wi-Fi in Settings, with networks R5 remembers. MediaTek MT7921 and MT7922 cards get a driver, Bluetooth included.
- IPv4 and IPv6, set up automatically or by hand, and your computer's name on the local network.
- Bluetooth mice, keyboards, game controllers, headphones and speakers, with their battery level in the Deskbar.
- Printers that speak AirPrint or IPP, and AirPlay speakers on your network.
- Cleaner sound from the mixer, a latency choice for music work, surround layouts for USB sound cards, virtual surround in headphones, and MIDI 2.0.

### Hardware and programs

- Game controllers from PlayStation, Xbox, Nintendo and 8BitDo, with a picture of your own model in Settings.
- A Power page for the battery, the processor profile, the screen brightness and what the lid does.
- Realtek SD card readers.
- Device Manager, to see every device in your computer and its driver.
- Aomi, a new web browser on the Servo engine. It's experimental, so WebPositive stays the default for now.

### Safer underneath

A program that sends the display server nonsense, a damaged picture, or a bad packet from the network or a Bluetooth device now gets a "no" instead of a crash. Other programs can't read your messages, passwords you type are wiped from memory once they've been checked, and system services no longer read anything from your home folder.

### What's next

Alpha 1 is a start. Next up are more graphics chips and Wi-Fi cards, a mail program called Sendan, updates over the internet, and a lot of polish. If something breaks, please tell us. That helps more than anything.
