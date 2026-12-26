<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# LibreSprite for R5

LibreSprite by David Capello and the contributors of Aseprite and LibreSprite, enhanced for R5 Operating System. It draws its own windows, so it keeps its own look.

| File | What it is |
|---|---|
| `libresprite.ref` | the seven source archives and the libraries to build against, each with its sha256 |
| `patches/r5.patch` | the changes in LibreSprite's own files (GPL version 2) |
| `src/haiku_support.cpp` | where the program and the person's settings are, and opening files, addresses and folders |
| `src/clip_haiku.cpp` | the clipboard |
| `src/LibreSprite.rdef` | signature, version and file types |
| `make-icon.py` | makes a vector icon of LibreSprite's own icon |
| `build-libresprite.sh` | builds the package, in WSL, after a Haiku build |

## What is different from HaikuPorts' 1.1~git-7

- **It finds its own data.** LibreSprite asks `/proc/self/exe` where it is, and Haiku has no such file. That is why HaikuPorts' package copies all the data to root's settings with an install script, where nobody else sees it. Now the program asks the system. The data is in `apps/LibreSprite/data`, the script is gone, and a person's own skins, palettes and scripts are in `~/config/settings/libresprite`.
- **The system's clipboard.** HaikuPorts' version used the clipboard of X11. A picture now goes to and from ShowImage, Screenshot and other programs, with its transparency. X11 is no longer needed.
- **No shell.** Opening a file, a folder or a page put its name in a command for the shell, so a file name with a quote in it could run a command. Now Tracker and the preferred program get the file itself.
- **An icon, a signature and file types**, so it is in "Open with". Every file opens in a window of its own.
- **The skin.** The skin called "Neutral Dark", LibreSprite's default, has the GPL version 3 in its folder. LibreSprite is under version 2 only. It is left out, and the classic skin is the default. A person can still add skins.
