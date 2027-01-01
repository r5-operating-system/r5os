<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# Postan, a Mastodon client for R5

The design of 29 Dec 2026. **Built:** Postan 1.0 came out in Appsolutely the same day (#6432). No Mastodon server was contacted for the design. The people, posts and servers in the pictures are invented.

Open `mastodon.html` in a browser: every picture, in R5 Modern, R5 and Classic, light and dark, with glass and without a GPU, in English, Dutch and German. The PNG files are the same page at 1:1.

## What the owner chose

- One window: the list, with the timeline beside it. A click on a post opens the side (conversation, reply, profile). The cross closes it.
- Haiku's own icons, with those of `icons/` where they fit.
- More than one account.
- Signing in starts in the program. The account is also in Settings, Online accounts.
- The words Mastodon itself uses on the web, in every language it has.
- No heading above the timeline. The list already shows where you are.
- Search is under the list, as in Settings.
- New Post and Check are buttons in the window. They are in the File menu too.

Used most: reading, writing, replying and following notifications.

- When the side opens, the window grows to the right and the timeline stays as wide. Without room on the screen, the two share the width.
- Version 1 is everything in the pictures and menus. Later: making polls, scheduled posts, managing custom feeds.
- The name is Postan, next to Sendan and Writan. Only a short web search was done, no trademark search.
- It comes in Appsolutely, with the code in `r5-apps`. It is not in the image.
- Mastodon's translations come along as separate files under their own license, see "Words and languages".

The short alternative was to offer Tokodon (KDE, GPL-3.0, 26.12.0 in HaikuPorts). Its package is 3.7 MB, and the Qt and KDE packages it needs are at least 55 MB more (not every dependency was counted). It does not look like R5. Tuba (GPL-3.0, 0.11.1) is 1.9 MB plus GTK 4 and libadwaita, about 26 MB.

## Menus

`menus-*.png` has all four. The keys are those of Sendan where the command is the same.

- **File:** New Post, Check for new posts, Mark all as read, Add account…, Settings…, About, Close, Quit
- **Edit:** Undo, Redo, Cut, Copy, Paste, Select all, Search
- **View:** the eight places of the list, Show boosts, Show replies, Scroll to top, Close side
- **Post:** Reply, Boost, Quote, Like, Save post, Translate, Copy link to post, Open in browser, Mute conversation, Mute, Block, Report, Edit, Delete & re-draft, Delete. The last three are gray on a post of someone else. The dots under a post open this menu.

## Words and languages

The labels are those of Mastodon 5.0.4 (18 Dec 2026), from `app/javascript/mastodon/locales`. Version 5 renamed a few things: Like, Saved Posts, Messages, Publish. Mastodon 4 still says Favorite and Bookmarks.

- 33 of the 106 language files, English included, have all 38 labels that were counted. Among them are nl, de, fr, es, it, pl, ru, tr, ja and Chinese. Others have a part; a missing label falls back to English.
- Texts that only this program has (the menu names, signing in, the status line) come from R5's own catalogs, in nl, de and fr.
- Plurals in those files are ICU messages. Haiku's `BStringFormat` reads that form, but the names of the values have to become numbers.
- **License:** Mastodon, translations included, is AGPL-3.0-or-later. R5's code is MIT. So they cannot be pasted into the code or R5's catalogs. The owner chose one data file per language, with Mastodon's license and credit, in the program's own package. The other way is to write our own translations; then there are three languages.
- `words.js` in this folder has the labels of three languages, for these pictures, under that license.
- Names of places stay as people wrote them. Text from right to left (Arabic, Hebrew, Persian) is not looked into.

## Facts about the API

Read in Mastodon's documentation and source on 29 Dec 2026. None of it was tried on a server.

- A program registers itself on every server (`POST /api/v1/apps`) and gets an ID and a secret. Then OAuth with a code. PKCE exists since 4.3. Tokens do not expire on Mastodon, and there is no refresh token.
- The limits differ per server and come from `GET /api/v2/instance`: 500 characters, four pictures and 1500 characters for a description are the documented examples. A link counts as 23 characters.
- Pictures go up first (`POST /api/v2/media`). A post with the same `Idempotency-Key` is not placed twice.
- Notifications come grouped from `GET /api/v2/notifications` since 4.3.
- New posts can come over a connection that stays open (server-sent events or WebSocket). R5 has no WebSocket class. The first form should work with `BHttpRequest`; that is untested. Asking every few minutes is the fallback.
- 300 requests in five minutes per account, 30 pictures in 30 minutes.
- Posts are HTML with a short list of tags.
- Mastodon's trademark policy: no "Mastodon" in the name of a product and no use of the logo without permission. Saying that it works with Mastodon is fine.

Other servers whose own documents say they speak this API: GoToSocial, Akkoma, Pleroma, Friendica and glitch-soc. Each differs in details. Pixelfed and Sharkey: not found out yet.

No native Haiku or BeOS client was found to build on. HaikuTwitter (HaikuArchives, last change 2017) is made for Twitter and can only serve as an example.

## Signing in

1. The person types the server. The program registers itself there.
2. The browser opens the server's own page. The password is never typed in this program.
3. The browser comes back to `127.0.0.1`, as with Online accounts today. When that fails, the server shows a code to paste.
4. The token and the server's secret go in the key store, keyring "Online accounts". Never in a settings file or a log.
5. Removing the account also revokes the token at the server.

## What exists and what is missing

| Piece | Exists in R5 or Haiku | Missing |
| --- | --- | --- |
| Signing in | `BSignInRequest`, `BOnlineAccount`, `BOnlineAccountRoster` (`libr5online`), key store | A provider with a server name, registration per server, tokens without refresh, the pasted code, revoking |
| Network | `BHttpRequest`, `BHttpForm`, `BJson` | The calls of this API; the open connection is untested |
| List at the left | `BSourceListView` | Nothing |
| Posts in the timeline | Nothing fits: rows of any height with text, links, a picture and buttons | A new view, in the program itself |
| Notifications | `BSummaryListView`, `BNotification` | Look at a round picture in a row |
| Menu, bar, buttons, fields | `BChromeView`, `BChromeMenuBar`, `BToolButton`, `BAccentButton`, `BTextField`, `BNote`, `BSegmentedControl` | Nothing |
| Writing | `BTextView`, `BSpellChecker` | A counter that knows links and mentions |
| Pictures | Translation Kit, `r5_account_picture_round()` | A store for pictures already loaded |
| Text of a post | `HtmlToText`, inside Sendan | Move it to a library, or a small reader for these few tags |
| Icons | Haiku's artwork, `icons/`, `r5_vector_icon_bitmap()` | Haiku has no heart; Like is the star |
| Languages | Locale Kit, `B_TRANSLATE`, `BStringFormat` | Reading Mastodon's files |

A video opens in MediaPlayer. A moving picture is shown still.

## Icons in the pictures

`icons/` has them as SVG. The first line of each names its source: `haiku/data/artwork/icons` (MIT), or `icons/svg` of this repository for Notifications, Check and the warning. The cross and the dots are line glyphs. The program would draw the vector icon at 16 or 20 pixels, not these files.

The owner chose Postan's own five icons on 29 Dec 2026: `postan` for the program, and `postan-login`, `postan-browser`, `postan-code` and `postan-not-found` for the four sign-in windows. They are in `icons/`, written by `scripts/generate-postan-icons.py`; `docs/ICONS.md` describes them. The page reads them from there, so it needs that change in the same checkout.

## Not found out yet

- Whether each other server accepts any port on `127.0.0.1`. Mastodon's sign-in library does, read in its source.
- How long timelines scroll with many pictures.
- Whether R5 can show a language that Haiku has no catalogs for.
