# Appsolutely: R5's app store, design choices

Owner decisions, 23 Nov 2026. On the roadmap since 23 Nov 2026 (`docs/ROADMAP.md`, Near term item 10, and the Named products row). Nothing is built.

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

## Icon (chosen: G2, owner, 23 Nov 2026)

`docs/design/appsolutely/appsolutely-icon.svg` (sheet `docs/design/appsolutely/icon-variants.png`, middle). The R5 wave pebble large, with HaikuDepot's own box icon (HVIF from `haiku/src/apps/haikudepot/HaikuDepot.rdef`) as a badge at the lower right, the same pattern as the Settings icon (pebble plus the preferences wrench). Under the R5 icon rule (own shadow dropped, one thin outline `#1b1b1b`, one cast shadow), rendered with the icon-rule trial scripts (`generated/icons-r5/trial`, outside git); checked at 128, 64 and 32 px on light and dark. Not drawn in Icon-O-Matic as HVIF yet. Licence: the box is MIT (Haiku); the pebble is R5 artwork, GPL-3.0-or-later, so the combined icon follows that until the owner decides on the artwork licence.

Rejected: F (pebble rising out of the box, looked like a loose ring), G (box badge too small at 32 px), H (pebble sticker unreadable at 32 px), and two versions without the yellow cube (the cardboard went with it).

## Facts and open points

- HaikuDepot already has a "featured" list driven by the server's prominence value (`haiku/src/apps/haikudepot/HaikuDepotConstants.h:124`, `packagemodel/PackageClassificationInfo.cpp`).
- Haiku's server only knows Haiku and HaikuPorts packages. R5's own apps need their description, screenshots and category from the R5 package repository; ratings for them have no source yet.
- How cleanly the engine is separated from `ui` is not checked in the code yet; only the folder layout was read.
- The automatic front page needs a rule for "popular" and "best rated" from the server's data; which fields exist is to be checked.
- Removing HaikuDepot touches any menu or link that opens it. (Haiku's Welcome page, which told users to use HaikuDepot, left the image on 10 Dec 2026.)
- Updates: R5's own system updates stay on the Software update page (`docs/design/INSTALL-UPDATE.md`). Where app updates appear (Appsolutely's "Updates" in the mockup) must match that design.
- Ratings and accounts on Haiku's server have their own usage conditions (`ui/UserUsageConditionsWindow.*`); check what that means for R5 users before relying on them.
- "Room for paid apps later": a price field and a buy flow are not designed yet; a payment provider, taxes and support are a separate decision.

## Sources and labels (owner, 20 Dec 2026)

Appsolutely is HaikuDepot rebuilt: its engine stays, its face changes (owner, 20 Dec 2026, the same direction as 23 Nov). It shows packages from more than one package repository ("source"). Mockup: `docs/design/appsolutely/sources-mockup.html` (pictures `store-*.png` in the same folder). Design only, nothing built.

### Decided

| # | Topic | Choice |
|---|---|---|
| S1 | Sources at the start | R5's own source and HaikuPorts. A person can turn on another source, such as RenkuPorts. RenkuOS's system source ("Renku") is never offered, because it carries its own `haiku` system package and could replace R5's system, the same reason R5 dropped Haiku's system source (`distro/image/r5_late_image:8-18`) |
| S2 | Label | One label only: the badge **"Made for R5"** on apps from R5's own source. It comes from the source, not from a list. Other apps have no label and no source name on the card. The front-page row keeps its title "Enhanced for R5 Operating System" (23 Nov) |
| S3 | An app in two sources | One card. Order: R5, then HaikuPorts, then other sources. The app page installs the first one; another source and version are behind "Install other version…" (L16), so the store's pick stays the normal choice (owner, 20 Dec 2026) |
| S4 | Untested apps | Shown. Every app from a turned-on source is visible; the "Made for R5" row and badge show what is R5's own |
| S5 | Turning a source on or off | Settings › Software update › Repositories (the tab of #5702), behind the lock. Appsolutely opens that tab from File › Sources… (L26); it has no source screen or menu of its own |
| S6 | Description, screenshots and reviews of R5's own apps | For now GitHub Pages (owner, 20 Dec 2026): the files the store fetches (`/__repository`, `/__reference`, `/__pkg/all-<source>-<lang>.json.gz`, `/__pkgicon/all.tar.gz`, `/__pkgscreenshot/`) are made by a script from a data folder in git and served as plain files. No reviews for R5's apps until an own small server for accounts and reviews exists (not Java, no copy of HaikuPorts); their Reviews tab is hidden until then. HaikuPorts' apps keep their data and reviews from Haiku's server. The store knows one server address today (`ServerSettings.cpp:22`, `CreateFullUrl` at `:56`), so Appsolutely gets a server address per source as part of building it (owner, 20 Dec 2026): R5's source from Pages, the rest from Haiku. Where the later review server runs: open |

### Store look (owner, 20 Dec 2026)

Five directions were put side by side first (`docs/design/appsolutely/options.html`, pictures `option-a.png` to `option-e.png`): A Haiku and the big stores, B like a Tracker window, C a gallery with screenshots first, D search first, E a magazine with stories. **The owner chose A.** The owner then asked that it look like a real Haiku/R5 program, not a clone of a Windows or Mac store, built from libr5ui and libr5icons, with current screenshots. The sketch is `docs/design/appsolutely/sources-mockup.html` (pictures `store-*.png`; real R5 screenshots from QEMU in `shots/`, Writan from its design picture).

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
| L10 | Screenshots | Only the program's content: no tab and no window frame around a screenshot (owner: the tabs made it look messy). Appsolutely shows what the program draws |
| L11 | Bottom bar icons | Haiku's own icons, not line glyphs: Magnify's loupe (Discover, owner's pick), the plain folder of Haiku's directory type (Categories), a closed package box drawn for R5 in Haiku's style (Installed, owner's pick, `docs/design/appsolutely/icons/`), SoftwareUpdater's icon (Updates). The chosen button is filled with the accent colour, white text, like the chosen category |
| L12 | R5 Modern | The store follows the chosen theme. With R5 Modern the window gets its round corners (18) and the banner, cards, tabs, fields and buttons round ones (8 for cards, as `BCard` in THEMING S1); with R5 and Classic they stay square |
| L14 | App icon | A package box with HaikuDepot's green check (owner's pick, 20 Dec 2026): `docs/design/appsolutely/icons/appsolutely-app-icon.hvif`, shapes in `appsol_sketches.py` (I1 Installed, I2 app icon), which loads `old4_sketches.py` and the repository's `scripts/floor_icon.py` |
| L15 | App heading | The app icon at the left, with the same space on every side (18 px; icon and block 112 px high), and the install block at the right the same height with the same space, everything else aligned beside it: name, one line, then a row of facts (no category line above the name: the category is in the facts row) as in Apple's and Microsoft's stores, each with a Haiku icon: rating (HaikuDepot's star), version (the package type), size (R5's NVMe drive icon, `r5_nvme_drive_icon.h`), category (the folder type), license (the plain text type) (owner, 20 Dec 2026) |
| L16 | Install | A block of its own at the right of the heading, with the heading's background and a thin border. The labels (Made for R5, Editor's pick) sit at the top of that block. Install sits low in it, with a small link "Install other version…" under it. The size is not repeated there, because it is in the facts row that opens the list of versions with their source. The store does not show the source here, because people should normally take the version the store picks (S3: R5 first). While installing the button itself fills as a progress bar in the accent colour with the percentage, a stop button beside it; after that it says Open (owner, 20 Dec 2026; replaces the progress ring and the source buttons) |
| L17 | Versions tab | A tab Versions, after Reviews, which also holds What's new (owner, 20 Dec 2026: one list, no separate What's new tab). Each row opens to show what is new in that version; the store's pick is open at the start; "Install other version…" opens it. A table with the columns Version, Source, Date, Size and an Install button per row; no labels in the rows, and no "Requires R5" column, because the store is for R5 (owner, 20 Dec 2026). The store's pick is marked under its version and has the blue button. A version that needs a newer R5 is grayed out and has "Update R5…" in place of Install, which opens Software update (the Microsoft Store only grays the button out). A newer version from HaikuPorts says "newer, not tested on R5" under its source. Whether a version needs a newer R5 comes from the package's own `requires` on the `haiku` package, whose version carries R5's build (Versioning in `AGENTS.md`) |
| L19 | Label colours | Labels are soft: a light tint with coloured text (Made for R5 pale yellow with dark gold text, Editor's pick a light accent tint, feature tags gray), not solid colours (owner, 20 Dec 2026; softens L5) |
| L20 | Hardware accelerated | Not shown anywhere: not as a label, not as a column in Versions, not in the texts (owner, 20 Dec 2026) |
| L21 | Bottom bar always visible | The window keeps the menu bar at the top and the bottom bar (Discover, Categories, search, Installed, Updates) at the bottom; only the page between them scrolls (owner, 20 Dec 2026) |
| L22 | Where reviews come from | Not shown: the score says "212 ratings", without naming Haiku's server (owner, 20 Dec 2026) |
| L23 | Labels only at Install | On the app page labels sit only in the install block. On cards and in lists (Discover, Categories, Search) "Made for R5" stays, but faint: gray text with a small gold dot, no fill, so it falls back into the card (owner, 20 Dec 2026) |
| L24 | Installed | A page of its own from the bottom bar: a heading with the number of apps and their size, Apps or Everything (Everything adds libraries and other packages), Sort; then a list with icon, name, version, size and date installed. Each row has only Uninstall, and "Update to …" (accent) when a newer version is there. A right click on an app gives "Show in Tracker". No labels and no source column (owner, 20 Dec 2026) |
| L25 | Updates | A page of its own from the bottom bar, the same list as Installed: a heading with the number of updates and the download size, and Update all (accent). Each row: icon, name, old → new version, download size and Update; a row opens to What's new in that version. Under it, "Now also from R5": an app installed from HaikuPorts that R5 now has too, with Switch to R5 and Not now (P3: nothing moves without a yes). R5 itself is updated in Settings › Software update, not here (owner, 20 Dec 2026) |
| L26 | Menu bar | File, View, Help. No Sources menu: sources are managed in Settings (S5); File has "Sources…", which opens Settings › Software update › Repositories (owner, 20 Dec 2026) |
| L18 | Extra labels | Besides "Made for R5" (from the source, S2) the store can show more labels, such as "Editor's pick" (accent colour with a star) and feature tags such as Hardware accelerated (gray). They sit in the install block, and on cards only Made for R5 and Editor's pick. Where Editor's pick and similar labels come from: R5's own app data (S6, a file first), not from the package (owner, 20 Dec 2026; widens S2, which allowed one label) |
| L13 | Categories | A page of its own from the bottom bar: the twelve categories of Haiku's server (Audio, Business, Development, Education, Fonts, Games, Graphics, Internet and Network, Productivity, Science and Mathematics, System and Utilities, Video), as cards like Settings home: a Haiku program icon, the name, one line, the number of apps and a few apps as labels (R5's own in yellow). The chosen category is drawn in the accent colour (blue by default; it follows the accent of Settings › Theme), as the chosen card on Settings home |
| L9 | App page | The heading (L15, L16), then the tabs About, Reviews, Versions at the top, centred, in the style of the Tracker page in Settings (owner, 20 Dec 2026). About holds a large screenshot on the left with the other screenshots in a column on the right, a short text with an Information block at its right (version, source, size, the R5 it needs, developer, license, website; owner, 20 Dec 2026: no Information tab), and a row "More like this". Reviews (owner, 20 Dec 2026; the usual name in other stores is "Ratings and reviews", too long for a tab) the score, a bar per star from 5 to 1, Write a review, then the written reviews with the version each was written for. Versions: L17 |

Which existing piece each part would use (rule: R5 libraries first, then Haiku):

| Piece | Existing class or call | Missing |
|---|---|---|
| Menu bar and bottom bar on glass | `BChromeMenuBar`, `BChromeView`, `BToolSeparator` (libr5ui) | nothing |
| Buttons in the bottom bar | `BToolButton` (libr5ui) | the count on Updates: check whether `BToolButton` has one; `BSidebarItem` has a count |
| Search field | `BTextField` (libr5ui, placeholder and right-edge hint) | "type anywhere": the window sends key presses to the field |
| Categories page | `BActionCard` (libr5ui; icon, title, summary, small labels; it already names the Store start page as its second user); category names from Haiku's server (`get-all-pkg-categories`) | nothing |
| Banner | `BCard`, `B_CARD_DOCUMENT` (libr5ui) | the turning pictures and dots: not in libr5ui |
| Install | `BAccentButton` (libr5ui); "Install other version…" opens a `BPopUpMenu` (Haiku) | the button that fills as a progress bar: not in libr5ui or Haiku (Haiku has `BStatusBar`, a separate bar) |
| Categories, source choice | `BSegmentedControl` (libr5ui) | nothing |
| App cards | `BChoiceCard` with `SetPicture()` (libr5ui); `BActionCard` names "the R5 Hub and Store start page" as its second user | the badge on a card: `BChoiceCard` has a tag; check that it can be yellow |
| Row of screenshots | `BCardStrip` (libr5ui) | nothing |
| Filters beside the results | `BSourceListView` (libr5ui), Haiku `BCheckBox`, `BRadioButton` | nothing |
| Result list | Haiku `BColumnListView` or libr5ui `BSummaryListView` | screenshots in a row: neither draws them |
| App page heading | `BPageHeader` (libr5ui) | nothing |
| App page tabs | `BSegmentedControl` over a `BCardLayout` (libr5ui and Haiku), as the Tracker page in Settings (`TrackerModule.cpp`) | nothing |
| Icons | `r5_vector_icon_bitmap()`, `r5_file_icon_bitmap()`, `r5_mime_icon_bitmap()` (libr5icons); the bottom bar's icons are HVIF resources in `Magnify.rdef`, the MIME type `application/x-vnd.be-directory`, `SoftwareUpdater.rdef`, and R5's own `appsolutely-installed.hvif` | nothing |
| Round corners with R5 Modern | the controls' own radius and `BCard`'s (THEMING S1) | `BChoiceCard` with a picture: check that the picture is clipped to the round corner |
| Engine | HaikuDepot's `model`, `packagemodel`, `packagemanagement`, `server`, `process`, `util` (copied, see above) | see "HaikuDepot code review": versions per source in the model, a server address per source, answering the solver's questions, showing errors |

Patterns from other stores (the owner named the Mac App Store, the Microsoft Store and Steam) are used only as ideas: search by what an app does, filters beside results, screenshots in results, a banner that turns. No store's look or artwork is copied.

### Facts (20 Dec 2026)

- **Sources R5 ships now.** HaikuPorts and R5OpenGL (Mesa/RADV), set in `distro/UserBuildConfig:16-24`. Haiku's system source is removed from the image (`distro/image/r5_late_image:12-18`). R5OpenGL's base URL is a placeholder; there is no online R5 package repository yet (`distro/packages/README.md`: R5 packages are GitHub Release assets with a pin, not a repository). The plan for one is on #4576 (owner, 2 Dec 2026): a separate repository with the packages as release assets and the index on GitHub Pages; whether the Package Kit follows GitHub's download redirect is not checked yet.
- **Priority in the Package Kit.** A repository config has a `priority` value (`haiku/src/kits/package/RepositoryConfig.cpp:36,185-202`; unset is 0, a repository's own default is 50, `RepositoryInfo.cpp:29`). The solver gives libsolv `-1 - priority` (`haiku/src/kits/package/solver/libsolv/LibsolvSolver.cpp:748`), so a lower number is preferred. What happens between two sources with the same priority (version first?) is not checked yet. HaikuPorts and RenkuOS's sources all use `priority 1`.
- **One entry per name in HaikuDepot.** HaikuDepot keeps its packages in a map keyed by package name (`haiku/src/apps/haikudepot/server/LocalPkgDataLoadProcess.cpp:768-776`), so two sources with the same name become one entry; which source it then shows is not checked. S3 needs Appsolutely to keep every source of a name and choose by the order above.
- **Server data per source.** HaikuDepot ties a source to the server's data by the repository identifier (`haiku/src/apps/haikudepot/server/ServerRepositoryDataUpdateProcess.cpp:99-122`). Haiku's server (`depot.haiku-os.org`, `ServerSettings.cpp:22`) knows Haiku and HaikuPorts only, so apps from R5's source or RenkuPorts get no descriptions, screenshots or ratings from it (S6).
- **The source decides the label.** Every source, HaikuPorts and RenkuOS's included, gives "Haiku Project" as vendor (RenkuOS `src/data/repository_infos/renku`, `renkuports`, `haikuports` on GitHub). Vendor can therefore not tell sources apart; the repository identifier can.
- **RenkuOS.** Two sources: "Renku", its system source (`https://renkuos.freemyip.com/repo/<arch>`, identifier `tag:renkuos.org,2026:repositories/renku/<arch>`), and "RenkuPorts" (`https://renkuports.druware.com/repo/<arch>`), built from `RenkuOS/RenkuOSPorts`, HaikuPorts with RenkuOS patches (MIT). What RenkuPorts packages require (which `haiku` version, RenkuOS-only libraries) is not checked yet.
- **Haiku packages on R5.** R5 keeps Haiku's APIs and `libbe` ABI (AGENTS.md, Compatibility). R5's system package version is `r1~beta6_r5_<BUILD>_<VERSION>`, which sorts above Haiku's `beta6_hrev...` (CHANGELOG, 9 Dec 2026), so a `haiku >= ...` requirement from HaikuPorts is met. An R5-only package asks for R5 by `haiku >= r1~beta6_r5_<N>` (CHANGELOG, Godot export templates). A HaikuPorts package that needs a library R5 replaced or dropped would still fail; that has to show up in testing, not in the solver.
- **What haikudepotserver needs (looked into 20 Dec 2026).** Java 25 or newer and PostgreSQL 14 or newer (`docs/local-development.md`). Two programs: the server itself (Spring Boot) and a second one for pictures (HDS-GS, also Java, which calls ImageMagick, optipng, oxipng, pngquant and Haiku's `hvif2png`) (`docs/architecture.md`). Haiku runs both as containers on Kubernetes (`docs/architecture.md`, `docs/deployment.md`). It checks for a mail service unless that is turned off (`docs/config.md`). How much memory and disk it uses: not found yet.
- **Free hosts for open source (looked into 20 Dec 2026).** The Oregon State Open Source Lab (OSUOSL) hosts open-source projects under an OSI license, managed or unmanaged, by request form (https://osuosl.org/services/hosting/policy/); it had money trouble in 2025, says it is solved, and is moving to Oregon's state data centre in 2026, so a request may take longer. AWS gives credits to open-source projects, mostly for testing and builds, not for running a service (https://aws.amazon.com/blogs/opensource/aws-promotional-credits-open-source-projects). Cloudflare's Project Alexandria (blog post of 27 Sep 2024, updated 15 Jul 2026) gives open-source projects that work on a non-profit basis and use an OSI license recurring yearly credits, sized per project, for Workers and Pages (more requests), R2 storage, and a higher plan; no amounts named, applying is through its page (not readable from here). That does not run a Java server with PostgreSQL, but it fits R5's plan without Java: the plain files on Pages, packages on R2 (which would also avoid GitHub's download redirect, an open point of #4576), and the small review server as a Worker. D1, Cloudflare's database, is not named in the post. Netlify hosts web pages and small functions. DigitalOcean's open-source credits are reported to be ending (one news report, not checked on its own site). Oracle's and Hetzner's offers: not looked into yet.
- **Free hosts in the Netherlands and Europe (looked into 20 Dec 2026, web search only, terms not confirmed with the hosts).** Netherlands: Greenhost (Amsterdam) ran eclips.is, free servers for internet-freedom projects; its outside funding ended 31 Oct 2024 and it moved to a free tier of up to EUR 50 a month per account (https://eclips.is/); whether R5 qualifies is not known. A Dutch sponsoring scheme of Hypernode for free hosting of open-source projects is listed on fondswervingonline.nl, but the listing is more than two years old. Quicksrv has servers in Amsterdam and sponsors open-source projects by e-mail request (https://quicksrv.io/sponsoring). Europe: ZMTO gives free servers to active projects under MIT, GPL or Apache with commits in the last three months (https://zmto.com/opensource); Simafri (France) gives a managed server of 2 CPUs, 4 GB memory and 50 GB disk (https://www.simafri.com/en/free-vps-for-open-source-projects/). TransIP: no programme for open-source projects found; it sponsors the OpenInfra Foundation, gave a server to the Dutch Linux users' group in 2016, and has a 30-day free trial of its cloud; asking them directly is the only way. Hetzner: a sponsoring programme for start-ups and open-source projects is named only by a third-party site, not found on Hetzner's own site. NLnet: gives money, not servers; its NGI Zero Commons Fund (EUR 5,000 to 50,000, anyone could apply, with a European dimension) had its last call on 1 Jun 2026, and one guide says the successor is Open Internet Stack with programmes such as Restack (not checked on nlnet.nl). Not looked into: Leaseweb, SURF, Netcup, OVH. 4 GB of memory is probably tight for two Java programs and PostgreSQL; not measured.
- **What the store asks of the depot server (looked into 20 Dec 2026).** HaikuDepot fetches its data as whole files by fixed addresses, with `If-Modified-Since` (`AbstractServerProcess.cpp:594`): the sources `/__repository/all-<lang>.json.gz` (`ServerRepositoryDataUpdateProcess.cpp:175`), categories and other lists `/__reference/all-<lang>.json.gz` (`ServerReferenceDataUpdateProcess.cpp:55`), the descriptions per source `/__pkg/all-<source>-<lang>.json.gz` (`ServerPkgDataUpdateProcess.cpp:301`), all icons `/__pkgicon/all.tar.gz` (`ServerIconExportUpdateProcess.cpp:232`) and screenshots under `/__pkgscreenshot/`. Those are plain files that a static host such as GitHub Pages can serve, made by a script from a data folder in git. Only accounts and reviews need a live server: about fifteen calls under `/__api/v2/` (`WebAppInterface.cpp`: user, user-rating, captcha, usage conditions, changelog, view counter, runtime information). Haiku's server is 687 Java files (91 of them tests) plus 118 TypeScript/JavaScript files for its web pages (GitHub tree of haiku/haikudepotserver, 20 Dec 2026); R5 needs only the part above. Java was Haiku's choice; the MIT license lets R5 write the same addresses in another language.
- **Checking packages.** The Package Kit checks a repository index against its checksum (`ValidateChecksumJob`); packages themselves carry no signature. HTTPS to the source is the only guard. R5's update channel list is signed (CHANGELOG, update service), but that covers R5's system updates only. A turned-on extra source is trusted as much as HaikuPorts; the Repositories tab should say so when a person adds one.

### R5 apps first (owner, 20 Dec 2026)

When an app is in more than one source, R5's version always comes first.

| # | Question | Decision |
|---|---|---|
| P1 | What Install installs | Always R5's version, also when HaikuPorts has a newer one. Done with source priority: R5's source gets 1 and R5's image gives HaikuPorts a worse number (10) |
| P2 | A newer version elsewhere | Shown only in the Versions tab ("newer, not tested on R5"); the app page shows nothing |
| P3 | Installed from HaikuPorts, later in R5 too | Updates asks whether to move to R5's version; nothing moves without a yes |
| P4 | Order in search and categories | R5 apps count more, but stand among the other results; no separate group |

Facts:

- The solver picks by source priority before it picks by version: `policy_filter_unwanted()` prunes to the highest priority (`haiku/src/libs/libsolv/solv/policy.c:651`) before `prune_best_arch_name_version()` (`:662`). A source with a better priority wins even with an older version.
- Haiku's number is turned around for libsolv: `repo->priority = -1 - priority` (`LibsolvSolver.cpp:748`), so a lower number wins. A remote source takes the number from its configuration (`SolverRepository.cpp:157`).
- HaikuPorts ships with priority 1 (`haiku/src/data/repository_infos/haikuports`), and 0 means "not set" (`RepositoryConfig.h:46`), so R5 cannot get a better number than 1. P1 therefore needs R5's image to give HaikuPorts a higher number. A person who changes it in Settings › Software update › Repositories can undo P1.
- Not looked into yet: P3. The priority pruning does not remove installed packages (comment at `policy.c:655`), so whether an update would move an app on its own, and how Updates asks first, still has to be worked out.

### HaikuDepot code review (20 Dec 2026)

Read from `haiku/src/apps/haikudepot` at this branch (`git archive HEAD`). Sizes in lines of .cpp and .h: `ui` 13,169; `textview` 7,773 (its own text layout for descriptions and reviews); `server` 7,490; `packagemodel` 4,896; `model` 4,291; `util` 2,766; `packagemanagement` 2,262; `process` 1,647; `ui_generic` 977; `icon` 712; `edits_generic` 627; `tar` 376.

What is good to keep:
- **The engine hardly knows the face.** Outside `ui`, two files include a `ui` header: `server/LocalRepositoryUpdateProcess.cpp:19` (`App.h`, for `IsFirstRun()` at `:117`) and `util/RatingUtils.cpp:13` (`SharedIcons.h`, star pictures at `:58-60`). Both are small to cut loose.
- **Server addresses sit in three files.** Only `ServerSettings.cpp`, `AbstractSingleFileServerProcess.cpp` and `WebAppInterface.cpp` build a server address (`ServerSettings::CreateFullUrl`). A server address per source (S6) changes those three and the processes that pass the source.
- **Download progress is already reported** per package (`PackageManager::ProgressPackageDownloadActive`), which the install button that fills (L16) needs.
- **The data format is plain JSON.** `server/schema/dumpexportpkg.json`, `dumpexportrepository.json`, `dumpexportreference.json`; a file is `{"info": {...}, "items": [...]}` (checked on Haiku's live `__pkg` file, 20 Dec 2026). R5's own files on Pages can be written by a script in that format.

What has to change for the design:
- **One package per name, one source per package.** The model keeps `std::map<BString, PackageInfoRef> fPackages` by name (`model/Model.h:207`, `Model.cpp:411`), and loading folds every source into one entry by name (`server/LocalPkgDataLoadProcess.cpp:84-91`, `AddPackage` at `:771`); a package has one `DepotName` (`packagemodel/PackageCoreInfo.h:58`). The Versions tab (L17), "Install other version…" (S3) and R5 first (P1) need the versions of every source kept side by side. This is the largest change in the engine.
- **The solver's questions are answered yes without asking.** `DecisionProvider::YesNoDecisionNeeded()` returns `true` and does nothing else (`model/DecisionProvider.cpp:12-18`). "Ask first" (P3) and any question the Package Kit asks (for example removing another package) need a real answer from the person.
- **Errors only go to the terminal.** `PackageManager::Warn()` prints to stderr ("TODO: Show alert to user", `packagemanagement/PackageManager.cpp:333`); `JobStateListener` does nothing on failure (`model/JobStateListener.cpp:28-42`). The store must show a failed install.
- **Alerts and `be_app` inside the engine.** `ServerHelper.cpp` (`:86`, `:147`, `:196`) and `PackageManager.cpp:412` open `BAlert`s, `ServerSettings.cpp:85` calls `be_app->Quit()`. Those move to the face, so the engine only reports.
- Smaller loose ends: no install location choice (`InstallPackageProcess.cpp:111`), the checksum and commit steps report nothing (`PackageManager.cpp:376-399`), password rules are hard coded (`util/ValidationUtils.cpp:124`), the API client is written by hand (`PopulatePkgUserRatingsFromServerProcess.cpp:60`).

Not reviewed yet: `ui` in detail (it is replaced), `textview` (kept or replaced by a Haiku text view: not decided), thread safety beyond the model's one `BLocker` (`model/Model.h:199`).

### Mock apps of R5 (owner, 20 Dec 2026)

A few made-up R5 apps so the store has R5 data before R5's own package source exists. They come as data files in the format above, made by a script from a folder in git, with the screenshots, and are marked as mock in their description. R5's source identifier for them is a placeholder (`tag:r5-operating-system.github.io,2026:repositories/appsolutely/x86_64`) until the package source of #4576 is set up.

### Open points

- Versions tab: whether an older version, or one from HaikuPorts, stays chosen at the next update. The solver picks by source priority (R5 first), so an update could move it back; whether the Package Kit can hold a version or a source for one package: not looked into yet.

- S6: later, where the review server runs and in which language.
- Same-name tie-break inside the solver, and what HaikuDepot's map shows today.
- What RenkuPorts packages require, before anyone suggests turning that source on.
- The online R5 source itself (#4576, 2 Dec comment).
