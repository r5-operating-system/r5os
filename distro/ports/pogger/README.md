<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# Pogger for R5

Pogger by Jaidyn Levesque, enhanced for R5 Operating System. The program is written again: no code of Pogger 0.0.1 is in it. The name, the idea, the icons and the way feeds and articles are kept as files come from Pogger.

| File | What it is |
|---|---|
| `pogger.ref` | the source archive with its sha256, and the HaikuPorts recipe that the package takes the place of |
| `src/FeedParser.cpp` | what is in a feed, dates, addresses and file names; plain C++ with pugixml |
| `src/Store.cpp` | the files of the feeds and the articles |
| `src/Updater.cpp` | the program that gets feeds from the network and saves new articles |
| `src/PoggerWindow.cpp`, `ReadingPane.cpp` | the window |
| `src/SideWindows.cpp` | the windows to add a feed, to change it, and with the settings |
| `src/PoggerDeskbar.cpp` | the item in the Deskbar, which looks at the clock |
| `../../apps/sendan/HtmlToText.cpp` | makes text of HTML, shared with Sendan |
| `tests/run.sh` | tests `FeedParser.cpp` on the build computer |
| `locales/` | the translations, a folder for each of the three programs |
| `build-pogger.sh` | builds the package, in WSL, after a Haiku build |

## Three programs

`Pogger` is the window. It does not use the network. `PoggerUpdater` does, and it is the only one that writes which articles were there before. It runs while there is something to do. `pogger_deskbar` is loaded by Deskbar, so it is small: once a minute it looks whether it is time, and then starts the updater.

When the window asked for the update, the window says what is new. Otherwise there is a notification.

## Where things are kept

An article is a file in `feeds` in the person's home, or in the folder chosen in the settings. The HTML is in the file, and the title, the feed, the address, the time and whether it was read are attributes. A feed is a file in `~/config/settings/Pogger/Subscriptions`. The file types and the attributes are those of Pogger 0.0.1, so its feeds and articles keep working. `Settings` in the same folder has its names too. When it says `/boot/home/feeds`, the folder in the person's own home is used.

In the file of a feed is a list of keys, one for each article that is in the feed now. An article that somebody threw away does not come back because of that list.

A new feed gives its newest 25 articles.

## What is different

- Articles are read in the window. Pogger 0.0.1 opened each one in a web browser, and the choice between its page and its text is gone with that. "Open in browser" opens the page.
- The address of a website is enough to add a feed.
- Only `http` and `https`. A feed cannot be a file on the disk any more.
- The choice for another browser is gone: the web browser of the system is used.
