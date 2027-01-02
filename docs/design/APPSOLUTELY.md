# Appsolutely: R5's app store, design choices

Owner decisions, 23 Nov 2026. On the roadmap since 23 Nov 2026 (`docs/ROADMAP.md`, Near term item 10, and the Named products row). **Built** in December 2026 (`distro/apps/appsolutely`).

## Decided

| Topic | Choice |
|---|---|
| Name | **Appsolutely** (owner; earlier candidates Cargo, Loadout, Packd, Shelf, Harbor, Bazaar, Ichiba; not "R5 Store"). No trademark check done yet |
| What it is | A real store, not a package tool: a front page with a featured banner, editor-style rows, categories, app pages with screenshots and ratings, one "Get" button (mockup in chat, 23 Nov 2026, R5 Modern look) |
| Base | Haiku's HaikuDepot copied into R5's tree (`distro/`), keeping its engine and replacing its face. HaikuDepot is MIT (273 headers checked); its original headers stay, R5 parts get SPDX-Snippet MIT tags |
| Engine kept | `model`, `packagemanagement`, `server`, `process`, `util` (about 130 files): installing and removing, the data from Haiku's server (`depot.haiku-os.org`: descriptions, screenshots, ratings, categories, prominence), background work |
| Face replaced | `ui` (37 files) becomes the Appsolutely store |
| Content | HaikuPorts apps and R5's own apps (from the R5 package repository). No web apps |
| Front page | Automatic: from the server's data (popular, best rated, prominence), no hand-picked list. R5's own apps have their own row, titled **"Enhanced for R5 Operating System"** (owner, 23 Nov 2026), with a small R5 badge on each app |
| Payment | Free apps only for now, but the design leaves room for a price and buying later |
| HaikuDepot | Removed from R5 once Appsolutely works |
| Source of an app | R5 remembers which source an installed package came from (`PackageSource`, CHANGELOG 22 Dec 2026). Updates come from that source; moving to R5 only happens with "Switch to R5" (owner, 22 Dec 2026) |
| Category page scroll | The header with the category stays in place and only the app table scrolls. The mockup scrolls the whole page; this one difference is kept on purpose (owner, 22 Dec 2026) |
| Way back from an app | The app page has the category page's back button, at the same place (owner, 25 Dec 2026). It names where it goes and does not scroll away. From a card under "More like this" it goes to the app before, at the same tab and place; Escape does the same |
| What an app requires | The app's page says before the install which packages come with it: a card "This app requires the following packages" under About, with names and sizes, and a line under Install ("Requires 13 packages, 18 MB"). A category's list has the number under the size ("+13 packages"). They are installed without a question (owner, 25 Dec 2026). See "What an app requires" below |
| When Appsolutely asks | Only when another installed package goes away, also when the app being uninstalled is required by others. Update all asks at most one question of this kind for all apps together. An older version of a package, or one from another source, is on the page before the install and gets no question. The administrator prompt and the window for real conflicts stay (owner, 25 Dec 2026) |

Apps from other makers, and on which systems an app works: `docs/design/APPSOLUTELY-MAKERS.md` (31 Dec 2026, a design).

## Icon (chosen: G2, owner, 23 Nov 2026)

`docs/design/appsolutely/appsolutely-icon.svg` (sheet `docs/design/appsolutely/icon-variants.png`, middle). The R5 wave pebble large, with HaikuDepot's own box icon (HVIF from `haiku/src/apps/haikudepot/HaikuDepot.rdef`) as a badge at the lower right, the same pattern as the Settings icon (pebble plus the preferences wrench). Under the R5 icon rule (own shadow dropped, one thin outline `#1b1b1b`, one cast shadow), rendered with the icon-rule trial scripts (`generated/icons-r5/trial`, outside git); checked at 128, 64 and 32 px on light and dark. Not drawn in Icon-O-Matic as HVIF yet. Licence: the box is MIT (Haiku); the pebble is R5 artwork, GPL-3.0-or-later, so the combined icon follows that until the owner decides on the artwork licence.

Rejected: F (pebble rising out of the box, looked like a loose ring), G (box badge too small at 32 px), H (pebble sticker unreadable at 32 px), and two versions without the yellow cube (the cardboard went with it).

## Store design (owner, 20 Dec 2026)

The choices the store was built from. The code names them by number (L17, P3). Where a choice here differs from "Decided" above, the one above is newer. The mockup is `docs/design/appsolutely/sources-mockup.html`. The full design, with the directions that were not chosen and the review of HaikuDepot's code, is in #5732.

### Sources and labels

| # | Topic | Choice |
|---|---|---|
| S1 | Sources at the start | R5's own source and HaikuPorts. A person can turn on another source, such as RenkuPorts. RenkuOS's system source ("Renku") is never offered, because it carries its own `haiku` system package and could replace R5's system, the same reason R5 dropped Haiku's system source (`distro/image/r5_late_image:8-18`) |
| S2 | Label | One label only: the badge **"Made for R5"** on apps from R5's own source. It comes from the source, not from a list. Other apps have no label and no source name on the card. The front-page row keeps its title "Enhanced for R5 Operating System" (23 Nov) |
| S3 | An app in two sources | One card. Order: R5, then HaikuPorts, then other sources. The app page installs the first one; another source and version are behind "Install other version…" (L16), so the store's pick stays the normal choice (owner, 20 Dec 2026) |
| S4 | Untested apps | Shown. Every app from a turned-on source is visible; the "Made for R5" row and badge show what is R5's own |
| S5 | Turning a source on or off | Settings › Software update › Repositories (the tab of #5702), behind the lock. Appsolutely opens that tab from File › Sources… (L26); it has no source screen or menu of its own |
| S6 | Description, screenshots and reviews of R5's own apps | From R5's own server, `apps.r5os.org`, since 25 Dec 2026. Before that the plan was GitHub Pages |

### The look

| # | Topic | Choice |
|---|---|---|
| L1 | Window | The R5 frame: yellow tab, menu bar (File, View, Sources, Help) and bottom bar on glass, as in Sendan; the plain panel without a GPU. Light or dark follows Settings › Theme |
| L2 | Search | A bar across the full width of the window at the bottom, like the buttons at the bottom of Doubles: Discover and Categories on the left, the search field in the middle, Installed and Updates (with a count) on the right. Typing anywhere starts a search. Search also matches what an app does ("card game" finds Patience). Results are a list with filters at the side (Only Made for R5, Installed, Free, category, sort) and two screenshots per row |
| L3 | Banner | At the top of Discover; it shows three or four apps in turn every few seconds, with dots to pick one. Without a GPU it swaps without the fade |
| L4 | Cards | Four per row, each with a screenshot across the top, then icon, name, one line and the badge |
| L5 | Badge | "Made for R5" in tab yellow with a slow sheen on a GPU, plain yellow without one |
| L6 | Get | (replaced by L16) The button turns into a ring that fills; you can keep looking, and the install goes on when the store closes; then it says Open |
| L7 | Ratings | Stars and a few reviews from Haiku's server, for apps that server knows. Writing a review needs an account on that server: not looked into yet |
| L8 | App updates | The Updates button in the bottom bar, with "Update all" at the top of its list. R5's own system stays in Settings › Software update |
| L9 | App page | The heading (L15, L16), then the tabs About, Reviews, Versions at the top, centred, in the style of the Tracker page in Settings (owner, 20 Dec 2026). About holds a large screenshot on the left with the other screenshots in a column on the right, a short text with an Information block at its right (version, source, size, the R5 it needs, developer, license, website; owner, 20 Dec 2026: no Information tab), and a row "More like this". Reviews (owner, 20 Dec 2026; the usual name in other stores is "Ratings and reviews", too long for a tab) the score, a bar per star from 5 to 1, Write a review, then the written reviews with the version each was written for. Versions: L17 |
| L10 | Screenshots | Only the program's content: no tab and no window frame around a screenshot (owner: the tabs made it look messy). Appsolutely shows what the program draws. Done for R5's own apps on 2 Jan 2027: 27 of the 30 pictures still had a tab |
| L11 | Bottom bar icons | Haiku's own icons, not line glyphs: Magnify's loupe (Discover, owner's pick), the plain folder of Haiku's directory type (Categories), a closed package box drawn for R5 in Haiku's style (Installed, owner's pick, `icons/hvif/appsolutely-installed.hvif`), SoftwareUpdater's icon (Updates). The chosen button is filled with the accent colour, white text, like the chosen category |
| L12 | R5 Modern | The store follows the chosen theme. With R5 Modern the window gets its round corners (18) and the banner, cards, tabs, fields and buttons round ones (8 for cards, as `BCard` in THEMING S1); with R5 and Classic they stay square |
| L13 | Categories | A page of its own from the bottom bar: the twelve categories of Haiku's server (Audio, Business, Development, Education, Fonts, Games, Graphics, Internet and Network, Productivity, Science and Mathematics, System and Utilities, Video), as cards like Settings home: a Haiku program icon, the name, one line, the number of apps and a few apps as labels (R5's own in yellow). The chosen category is drawn in the accent colour (blue by default; it follows the accent of Settings › Theme), as the chosen card on Settings home |
| L14 | App icon | A package box with HaikuDepot's green check (owner's pick, 20 Dec 2026): `icons/hvif/appsolutely.hvif`, shapes in `appsol_sketches.py` (I1 Installed, I2 app icon), which loads `old4_sketches.py` and the repository's `scripts/floor_icon.py` |
| L15 | App heading | The app icon at the left, with the same space on every side (18 px; icon and block 112 px high), and the install block at the right the same height with the same space, everything else aligned beside it: name, one line, then a row of facts (no category line above the name: the category is in the facts row) as in Apple's and Microsoft's stores, each with a Haiku icon: rating (HaikuDepot's star), version (the package type), size (R5's NVMe drive icon, `r5_nvme_drive_icon.h`), category (the folder type), license (the plain text type) (owner, 20 Dec 2026) |
| L16 | Install | A block of its own at the right of the heading, with the heading's background and a thin border. The labels (Made for R5, Editor's pick) sit at the top of that block. Install sits low in it, with a small link "Install other version…" under it. The size is not repeated there, because it is in the facts row that opens the list of versions with their source. The store does not show the source here, because people should normally take the version the store picks (S3: R5 first). While installing the button itself fills as a progress bar in the accent colour with the percentage, a stop button beside it; after that it says Open (owner, 20 Dec 2026; replaces the progress ring and the source buttons) |
| L17 | Versions tab | A tab Versions, after Reviews, which also holds What's new (owner, 20 Dec 2026: one list, no separate What's new tab). Each row opens to show what is new in that version; the store's pick is open at the start; "Install other version…" opens it. A table with the columns Version, Source, Date, Size and an Install button per row; no labels in the rows, and no "Requires R5" column, because the store is for R5 (owner, 20 Dec 2026). The store's pick is marked under its version and has the blue button. A version that needs a newer R5 is grayed out and has "Update R5…" in place of Install, which opens Software update (the Microsoft Store only grays the button out). A newer version from HaikuPorts says "newer, not tested on R5" under its source. Whether a version needs a newer R5 comes from the package's own `requires` on the `haiku` package, whose version carries R5's build (Versioning in `AGENTS.md`) |
| L18 | Extra labels | Besides "Made for R5" (from the source, S2) the store can show more labels, such as "Editor's pick" (accent colour with a star) and feature tags such as Hardware accelerated (gray). They sit in the install block, and on cards only Made for R5 and Editor's pick. Where Editor's pick and similar labels come from: R5's own app data (S6, a file first), not from the package (owner, 20 Dec 2026; widens S2, which allowed one label) |
| L19 | Label colours | Labels are soft: a light tint with coloured text (Made for R5 pale yellow with dark gold text, Editor's pick a light accent tint, feature tags gray), not solid colours (owner, 20 Dec 2026; softens L5) |
| L20 | Hardware accelerated | Not shown anywhere: not as a label, not as a column in Versions, not in the texts (owner, 20 Dec 2026) |
| L21 | Bottom bar always visible | The window keeps the menu bar at the top and the bottom bar (Discover, Categories, search, Installed, Updates) at the bottom; only the page between them scrolls (owner, 20 Dec 2026) |
| L22 | Where reviews come from | Not shown: the score says "212 ratings", without naming Haiku's server (owner, 20 Dec 2026) |
| L23 | Labels only at Install | On the app page labels sit only in the install block. On cards and in lists (Discover, Categories, Search) "Made for R5" stays, but faint: gray text with a small gold dot, no fill, so it falls back into the card (owner, 20 Dec 2026) |
| L24 | Installed | A page of its own from the bottom bar: a heading with the number of apps and their size, Apps or Everything (Everything adds libraries and other packages), Sort; then a list with icon, name, version, size and date installed. Each row has only Uninstall, and "Update to …" (accent) when a newer version is there. A right click on an app gives "Show in Tracker". No labels and no source column (owner, 20 Dec 2026) |
| L25 | Updates | A page of its own from the bottom bar, the same list as Installed: a heading with the number of updates and the download size, and Update all (accent). Each row: icon, name, old → new version, download size and Update; a row opens to What's new in that version. Under it, "Now also from R5": an app installed from HaikuPorts that R5 now has too, with Switch to R5 and Not now (P3: nothing moves without a yes). R5 itself is updated in Settings › Software update, not here (owner, 20 Dec 2026) |
| L26 | Menu bar | File, View, Help. No Sources menu: sources are managed in Settings (S5); File has "Sources…", which opens Settings › Software update › Repositories (owner, 20 Dec 2026) |
| L27 | The piece on a card | A card shows the part that says what the app is, not the top of its window (owner, 2 Jan 2027; mockup `docs/design/appsolutely/cards-mockup.png`, choice E). A game shows its whole board, as large as fits, and the colours of its window go on beside it; another program fills the place from the top of its content. The same piece is in search and in a category. Where it is, is in `distro/appsolutely/apps.json` ("card"). The app's page shows the whole content. Apps of HaikuPorts name no piece and fill the place from the top of their screenshot, as before |
| L28 | The banner's background | A blurred and turned piece of the app itself behind the whole banner, paler at the left, where the text is; the piece of L27 stands straight on it with a soft shadow (owner, 2 Jan 2027; mockup `docs/design/appsolutely/banner-mockup.png`, choice 2). Coloured parts of the screenshot count more than white and gray, so a pale program also gets colours. Made on the processor (`StoreBackdrop.cpp`), so it is the same without a GPU |

### R5 apps first

| # | Question | Choice |
|---|---|---|
| P1 | What Install installs | Always R5's version, also when HaikuPorts has a newer one. Done with source priority: R5's source gets 1 and R5's image gives HaikuPorts a worse number (10) |
| P2 | A newer version elsewhere | Shown only in the Versions tab ("newer, not tested on R5"); the app page shows nothing |
| P3 | Installed from HaikuPorts, later in R5 too | Updates asks whether to move to R5's version; nothing moves without a yes |
| P4 | Order in search and categories | R5 apps count more, but stand among the other results; no separate group |

## What an app requires

Mockup: `docs/design/appsolutely/dependencies-mockup.html` (owner, 25 Dec 2026). The owner's wish: see the window "Package changes" as little as possible. Appsolutely does not have that window any more; the package daemon keeps its own.

- `InstallPlanner` works out what an install or an update does, on a thread of its own at low priority, with the Package Kit's solver and the repository files on the disk. It downloads nothing and changes nothing. It does so after the apps have loaded and after each install, update or removal: first the app on the screen and the updates, then every app that can be installed. A package that is no app gets its plan when its page opens.
- Cost: reading the packages took 265 ms and building the solver's pool 81 ms in R5 in QEMU (21 Dec 2026, 9941 packages). One plan took 0.2 ms in the middle and 10.6 ms at most on the build computer, over the 9814 packages of HaikuPorts (25 Dec 2026).
- Of those, 9687 could be solved with the packages of the R5 image as installed: 5063 required nothing else, 4624 did. None removed another package and none went back to an older version.
- A package counts as removed when it goes and nothing with its name takes its place (`PackageManager::CollectRemovedPackages()`). The planner and the install use the same call. The install checks again after it has refreshed the repositories.
- Sizes come from the depot server. When one is not known, the total is left out and the number stays.
- Update all still runs one job per app. Its question comes from the plans of all updates together; a job only asks again when it would remove something that was not in that question.
- "Install other version…" does not show what that version requires; it asks when something goes away, as every install.

## Facts and open points

Written on 23 Nov 2026, before the build. R5's own apps have their data and packages from R5's own server since 25 Dec 2026 (`CHANGELOG.md`). HaikuDepot left the image on 1 Jan 2027. Since 1 Jan 2027 a package file (`.hpkg`) opens in Appsolutely (#5933): it has the page of an app, with the file's name in Information, and Install installs that file.

- HaikuDepot already has a "featured" list driven by the server's prominence value (`haiku/src/apps/haikudepot/HaikuDepotConstants.h:124`, `packagemodel/PackageClassificationInfo.cpp`).
- Haiku's server only knows Haiku and HaikuPorts packages. R5's own apps need their description, screenshots and category from the R5 package repository; their reviews are in "Reviews on R5's review server" below.
- How cleanly the engine is separated from `ui` is not checked in the code yet; only the folder layout was read.
- The automatic front page needs a rule for "popular" and "best rated" from the server's data; which fields exist is to be checked.
- Removing HaikuDepot touches any menu or link that opens it. (Haiku's Welcome page, which told users to use HaikuDepot, left the image on 10 Dec 2026.)
- Updates: R5's own system updates stay on the Software update page (`docs/design/INSTALL-UPDATE.md`). Where app updates appear (Appsolutely's "Updates" in the mockup) must match that design.
- Ratings and accounts on Haiku's server have their own usage conditions (`ui/UserUsageConditionsWindow.*`); check what that means for R5 users before relying on them.
- "Room for paid apps later": a price field and a buy flow are not designed yet; a payment provider, taxes and support are a separate decision.

## Reviews on R5's review server

Apps from R5's own source have their reviews on a server of R5's own, `appsolutely-reviews`. Its calls have the names and the form of Haiku Depot Server's, so the engine reads the answers with the code it had. Reviews of HaikuPorts' apps stay on Haiku's server, and the store only reads those.

| File | What it does |
|---|---|
| `ReviewServer` | One call: https, no redirects, 20 seconds, the path and the outcome in the log and nothing else. `Start()` does it on a thread and posts the answer |
| `ReviewAccount` | The session of this computer, in the key store |
| `ReviewWindows` | Sign in, Review, Report, Account and Terms |
| `AppPage` | The Reviews tab: the person's own review first, then the others |

`ServerSettings::ReviewServerUrl()` is the address. It is empty until there is a public server, and then nothing of this shows. `ReviewAccount::Load()` can make the key store ask the person something, so it only runs on the thread of a call.

### Trying it in QEMU

1. Start the server on the host as its README says, with `-mail-folder`: the codes come as files in that folder.
2. Give the guest a way to it, from the host: `ssh -R 8080:127.0.0.1:8080` to the guest's sshd.
3. In the guest, put `http://127.0.0.1:8080` in `~/config/settings/Appsolutely/review_server` and start Appsolutely.
4. Open an app from R5's source and its Reviews tab. Look at each window in light and dark, with and without glass:
   - Write a review, sign in, a wrong code, the name, the terms, Post. The review is there with "Waiting for approval".
   - `reviewctl approve`, then Refresh: the label is gone.
   - Edit, Remove, and Report on a review of a second account.
   - Account: Sign out, Save…, Delete….
   - Quit and start again: still signed in.
   - Stop the server and post: the window keeps the text and says the server cannot be reached.
5. Take the file away and start again: no Account… in the File menu and no Write a review.
