<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
## Known limits

- It's an alpha. Things will break, and if you install R5 on a disk, you could lose what's on it.
- It runs on 64-bit PCs (x86_64) only.
- Secure Boot has to be off.
- On most computers the processor does all the drawing. That works, just slower. The graphics card takes over only on selected hardware.
- Wi-Fi works with some network cards, not all.
- The installer can use a whole disk, or free space next to Windows. It can't shrink Windows yet, so make the free space in Windows first (Disk Management, Shrink Volume). R5 then adds its own start menu, which starts Windows after 10 seconds unless you pick R5.
- If Windows uses BitLocker, have your recovery key ready. Windows may ask for it when it starts from R5's menu.
- R5 can't update itself online yet. For a newer version, download the next release.
- Some programs and settings aren't translated yet.

Found a bug? Report it on [GitHub](https://github.com/r5-operating-system/r5os/issues).
