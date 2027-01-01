<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Sendan: a native R5 email client (design)

Status: design. The owner set the plan in question rounds on 9 Dec 2026 (round 1: the plan, round 2: the look of every window, feature parity, Graph). **Built since:** Sendan (`distro/apps/sendan`) and the Online accounts page (`distro/online`). Sendan is not in the menu yet, on purpose (owner, 19 Dec 2026).

Sendan is R5's email program. It looks and feels a bit like Mail on Windows (folders, list and reading pane side by side), but it is built the BeOS way. Every message is a file on BFS with `MAIL:` attributes, so Tracker queries, the Deskbar and other programs keep working. Fetching and sending stay with Haiku's `mail_daemon`. Accounts live in one Settings page that the Cloud Kit can use later.

## The mockup is the reference

The owner, 9 Dec 2026: the windows are built one to one after the mockup in `mail-mockup/`. Where this text and the mockup differ, ask the owner; do not pick one. The sizes, spacing, colours, labels and icons come from `sendan.html` and its CSS, read in a browser. Each state opens directly with a hash:

| Window | State |
|---|---|
| Main window, HTML mail | `sendan.html#html-clean`, `#html-modern-clean`, `#html-dark-clean`, `#html-flat-clean` (no GPU) |
| Main window, plain text, compact list | `sendan.html#plain-compact-clean` |
| New message | `sendan.html#compose-clean`, `#compose-modern-dark-clean` |
| Settings, Online accounts | `sendan.html#settings-clean`, `#settings-modern-clean` |
| Settings, Add account | `sendan.html#addacct-clean` |
| Sendan settings | `sendan.html#prefsread-clean`, `#prefswrite-clean` |
| Message list options (A was chosen) | `list-options.html` |

Every state exists in R5 and R5 Modern, light and dark, with and without GPU: combine the words in the hash (`modern`, `dark`, `flat`, `compact`). The mockup draws with web fonts and SVG copies of Haiku icons; the program uses Manrope from the system, the real HVIF icons and the R5 control look. The mockup draws the controls the way those look today.

## Decisions

| # | Question | Decision (owner, 9 Dec 2026) |
|---|---|---|
| 1 | Extend Haiku Mail or make a new app | **A new app on Haiku's engine.** A new R5 window on `mail_daemon`, `libmail` and the BFS mail files. Haiku's Mail stays installed |
| 2 | Where accounts live in Settings | **Accounts > Online accounts**, a new page under the Accounts category. Later the Cloud Kit uses the same Microsoft and Google sign-in, so one sign-in covers both mail and files |
| 3 | Providers in the first version | **Microsoft and Gmail, plus "Other account"** with ready-made settings for iCloud, Yahoo, Fastmail, and GMX and WEB.DE (app password or the account password), and plain IMAP. **Proton comes later**, after Proton Mail Bridge is ported (see "Proton") |
| 4 | Sign-in without a browser engine in the app | **Through the browser.** Settings opens the provider's sign-in page in R5's browser and gets the answer back on a loopback address (RFC 8252). No web view in Settings |
| 5 | Window layout | **Three columns**, like Mail on Windows: accounts and folders on the left, the message list in the middle (two lines per message), the reading pane on the right. A double click opens a message in a window of its own |
| 6 | HTML mail | **Servo, locked down.** Asked on 9 Dec: "can you use our Servo port for this?" Decision: the reading pane shows HTML with `BServoView` (`libr5servo.so`). Scripts are off, and Servo makes no network requests of its own: Sendan supplies every resource. Pictures inside the message show. Pictures from the internet show only after a click on "Show pictures". Without Servo, or for a plain-text message, the pane is a text view |
| 7 | Notifications | **A notification and a count.** An R5 notification with the sender and the subject, and a click opens that message. The number of unread messages sits on Sendan's Deskbar icon. Each account turns notifications on or off on the Online accounts page |
| 8 | Name | **Sendan** (owner's own name, in the line of Writan). Signature `application/x-vnd.R5-Sendan` |
| 9 | Servo conditions | Confirmed with decision 6: scripts off, no own network traffic, internet pictures after a click, plain text without Servo |
| 10 | Gmail and Google's paid check | **App password now, Google sign-in in test mode.** Anyone can add Gmail with a Google app password, which is free but needs 2-Step Verification. Sign in with Google stays in Google's test mode for the R5 team and testers (at most 100). Before a release the owner decides whether the yearly security assessment (CASA) is worth the money |
| 11 | Default mail program | **Sendan** opens mail files (`text/x-email`), drafts (`text/x-vnd.Be-MailDraft`, since 23 Dec 2026) and `mailto:` links. Haiku's Mail stays installed and can be picked with "Open with" |
| 12 | Microsoft: IMAP or Microsoft Graph | **Microsoft Graph from the first version** (owner: "Graph meteen"). Microsoft accounts fetch and send through Graph, not IMAP and SMTP. Graph also opens what IMAP cannot give for Microsoft later (automatic replies, server rules, categories, calendar, contacts), and it works where a Microsoft 365 administrator turned IMAP off. All other providers stay on IMAP and SMTP |
| 13 | Message list | **Two lines, as Tracker shows mail** (option A of `mail-mockup/list-options.html`): the sender and the time, then the subject. No preview line. Roomy and Compact, chosen in View |
| 14 | Unread | **Bold, with Haiku's unread mail icon** |
| 15 | Buttons on a row | **On hover: mark read or unread, Reply, Move to Trash** |
| 16 | Glass | **Only the chrome**: the window frame and a toolbar across the whole width. The folder column, the list and the reading pane are opaque |
| 17 | Main window | **Haiku Mail's toolbar** (New, Reply, Forward, Print, Trash, Next, Unread, Previous) with Haiku's icons, and a **Queries** section under the accounts with live queries (Unread mail, From family, With attachments) |
| 18 | New message | **Minimal, as Gmail on the web**: To, Subject and the text. A "Cc, Bcc" button shows From, Cc and Bcc. The formatting bar sits above the text from the start, with Writan's buttons (no Style, no Table). Attachments are a `BCardStrip` under the text, with an "Add attachment…" end card |
| 19 | Send icon | Stays as drawn now. A better one is a separate issue later (owner) |
| 20 | Online accounts page | Each account says what it is used for ("Use this account for: Mail, in Sendan"), because an online account can later also be storage, sync or VPN. Subtitle and card: **"Mail and other online services"**. The account cards are a `BCardStrip` |
| 21 | Online accounts icon | **The Locale globe with People as an overlay at the lower left, and no wrench.** An exception to the wrench rule of `AGENTS.md` (Settings window), decided by the owner on 9 Dec 2026 and written into `AGENTS.md` with the owner's yes of 10 Dec 2026 |
| 22 | Sendan's own settings | A `BSettingsWindow` like Writan's, with the pages Reading, Writing and Signatures, holding Haiku Mail's settings (`Prefs.cpp:158-256`) |
| 23 | Feature parity | Sendan aims at the mail part of the new Outlook for Windows. First version: conversations, flag, undo send, send later, read receipts. Later: pin, snooze. Rules: later, [#5094](https://github.com/r5-operating-system/r5os/issues/5094). See "Feature parity with Mail for Windows" |
| 24 | Card corners | Under R5 Modern every card strip has round corners (8), the attachments and the account cards too |
| 25 | App icon | Replaced on 20 Dec 2026 by an open envelope in Haiku's perspective (`docs/design/ICON-PERSPECTIVE.md`, section 18; `docs/ICONS.md`, "The Sendan program icon"). Before: **Writan's tile with an envelope drawn as one line** in the R5 pebble colours, its shadow to the lower left, no black outline. The same tile, perspective and shadows as Writan (`scripts/build_writan_svg.py`), so the two read as one family. Rejected on the way: Haiku's envelope or mailbox on the tile, a V, a paper plane, an arrow, a Y, an @, and a stamp in the corner. Files: `mail-mockup/sendan-icon.svg` and `sendan-icon-flat.svg` (the flat design with the perspective matrix), GPL-3.0-or-later like Writan's icon because of the pebble colours. In the implementation round they move to `distro/artwork/` with their own build script, and the HVIF keeps the flat paths with HVIF's perspective transformer, as Writan's does |
| 26 | Search (owner, 10 Dec 2026) | **A field above the message list** with a menu for "This folder" or "All mail" (option 1A of `mail-mockup/sendan-rest.html`). It filters while you type and looks in the subject, the sender and To. "All mail" is a `BQuery` on the MAIL: attributes; "This folder" filters the list already loaded. Escape or another folder ends the search |
| 27 | Move to and junk (owner, 10 Dec 2026) | **Message > Move to** lists the folders of the message's account ("New folder…" waits until the IMAP add-on makes a folder on the server too). **Mark as junk** (Alt+Shift+J) moves it to that account's Junk folder; inside Junk the item reads **Not junk** and moves it back to the Inbox. Dragging a message onto a folder in the left column moves it too (option 2A) |
| 28 | Send later (owner, 10 Dec 2026) | **Send is a button with a menu:** Send now, then under "Send later" Tomorrow morning (08:00), Tomorrow afternoon (13:00), Monday morning (08:00) and "Choose a time…", a calendar and a time (option 3A). The message waits in the outbox with the time in `MAIL:send_at`, and `mail_daemon` sends it then. When the computer is off at that time, it goes as soon as it starts again |
| 29 | Read receipts (owner, 10 Dec 2026) | **A note above the message** when it asks for a receipt: "<name> asks for a read receipt." with "Don't send" and "Send receipt" (option 4A). The Reading settings say what happens when a sender asks: Ask me (default), Always send, Never send. The receipt follows RFC 8098, and Sendan asks once per message (`MAIL:receipt`) |

## Inventory

Reuse first. This is the table of rule 3 (`AGENTS.md`, `docs/LIBR5.md`), shown to the owner on 9 Dec 2026.

| Piece | Exists (Haiku or R5) | Missing |
|---|---|---|
| A message as a file | `MAIL:` attributes and the type `text/x-email` (`headers/os/mail/E-mail.h`): `MAIL:from`, `MAIL:to`, `MAIL:subject`, `MAIL:when`, `MAIL:status`, `MAIL:flags`, `MAIL:read`, `MAIL:thread`, `MAIL:account`, `MAIL:account_id`. Indexed, so Tracker queries work. `text/x-partial-email` for a header-only message. `BEmailMessage` reads and writes them | Nothing. Sendan adds no attributes of its own in the first version |
| Fetch and send | `mail_daemon` (`src/servers/mail`) with the add-ons `imap`, `pop3` and `smtp` (`src/add-ons/mail_daemon`), filters `spam_filter`, `match_header`, `notifier`, `fortune`. `BMailDaemon` (`MailDaemon.h`) to check now, send now, count new mail. R5 already has two fixes in `distro/mail` (POP3 flush, the obsolete UT zone) | IMAP `IDLE` (`IMAPConnectionWorker.cpp:879`: "Idle mode is not yet implemented"), delete and move on the server (`IMAPFolder.cpp:251`, `:479`, TODOs), `MOVE` and `UIDPLUS`. `STARTTLS` in SMTP and IMAP (only implicit TLS on 465 and 993 today; Microsoft and iCloud send only on 587 with STARTTLS). SASL `XOAUTH2` and `OAUTHBEARER` in IMAP and SMTP (only LOGIN, PLAIN, CRAM-MD5, DIGEST-MD5 today). A `graph` protocol add-on for Microsoft (decision 12) |
| Account settings | `BMailAccounts`, `BMailAccountSettings` (`MailSettings.h`), one BMessage file per account in `~/config/settings/Mail/accounts/`. Haiku's E-mail preferences (`src/preferences/mail`) with `AutoConfig` (MX lookup by `DNSQuery`) and the `ProviderInfo` list | A link from a mail account to an online account (one field), the Settings page |
| Passwords | `BKeyStore`, `BPasswordKey` (`headers/os/app/KeyStore.h`). R5's `keystore_server` (`distro/keystore`) encrypts the key store with the sign-in password through the Security Kit (`KeyStoreCrypto.cpp`), with "may this application use this key?" (`AppAccessRequestWindow`). Try R5 keeps it in memory only (`docs/MULTIUSER.md`) | Haiku's mail keeps the password in the account file, only XORed with a fixed key (`src/kits/mail/crypt.cpp`). That moves to the key store (see "Secrets") |
| Online accounts | Users and Accounts under Accounts (`distro/settings/AccountsModule.cpp`) is for the people on this computer, not online services. The Cloud Kit (owner, 23 Nov 2026) needs the same Microsoft and Google sign-in, but it is a plan with no code | OAuth 2.0 sign-in, token refresh, the account list: a small shared library (see "Online Accounts Kit"). The Settings page `online` |
| Settings page frame | `ModuleAPI.md`, `BPageHeader`, `BActionCard`, `BChoiceCard`, `BTextField`, `BPasswordControl`, `BNote`, `BAccentButton`, `BSegmentedControl` (libr5ui, `docs/APPEARANCE-KIT.md`) | Only the page |
| Main window | `BSidebar`, `BSidebarItem` (folding list with a count), `BToolButton`, `BAboutPanel`, `BSettingsWindow` (libr5ui). `BQuery` and live queries for the list. `BColumnListView` (Haiku private shared kit, used by Tracker-like programs) | The two-line message list row, the reading pane header. Haiku's Mail opens one message per window and leaves mailboxes to Tracker |
| HTML mail | `BServoView` (`<r5/BServoView.h>`, `libr5servo.so`, package `r5servo`, R5Book `servo-view.html`) with `LoadHTML()`. Haiku's Mail shows plain text only | A switch to turn scripts off, and a hook that answers every resource load (`cid:` pictures from the message, internet pictures only after a click). Both go in servo-haiku first (see "HTML mail") |
| Compose | Haiku Mail's `AddressTextControl` (People lookup), `Enclosures`, `Signature`. Spelling: `BSpellChecker` (`libr5spell.so`). Formatted text: `BTextView` with a `text_run_array`, as StyledEdit does. The toolbar: `BToolButton` and the `libr5icons` glyphs, in the shape of Writan's (`WritanWindow.cpp:1200-1265`). Attachment pictures: `r5_file_thumbnail_bitmap()`, else `r5_file_icon_bitmap()` (`libr5icons`) | Writan's editor (`PageView`, `TextLayout`) lives in the Writan program, not in a library, so Sendan does not use it. R5 has no HTML writer (`distro/translators`: docx, odt, r5document, rtf, stxt): Sendan writes the HTML part from the text runs itself. Bulleted and numbered lists need a little code on top of `BTextView` |
| Contacts | People files (`application/x-person`, `META:email` and the other `META:` attributes), queried by Haiku Mail's address field | Nothing |
| Notifications and Deskbar | The `notifier` filter (`BNotification`), the Deskbar view of `mail_daemon` (`DeskbarView.cpp`), R5's notification server and its style | A click target on the notification (`BNotification::SetOnClickApp` and a file ref exist), the count on Sendan's icon |
| Translation | `B_TRANSLATE`, catkeys in `distro/catalogs` (`translations-rule`) | Only Sendan's own strings |

## How the parts fit

```
Settings > Accounts > Online accounts            Sendan (the window)
  |  add, remove, sign in                           |  reads files, queries,
  v                                                 |  asks mail_daemon to
libr5online.so  ---- tokens ---->  keystore_server  |  check, send, move
  ^  (refresh)                         ^            v
  |                                    |       mail_daemon + add-ons
  +------- imap / smtp add-ons --------+       (imap, smtp, filters)
                                                    |
                                           ~/mail/<account>/<folder>/*  (BFS files with MAIL: attributes)
```

- **Sendan never talks to a mail server.** It shows the files that `mail_daemon` writes, and asks `mail_daemon` to fetch, send, move, delete and mark. So Tracker, a query in the Deskbar, and another mail program see the same mail.
- **`mail_daemon` stays the engine.** The changes are fixes in the add-ons (IDLE, server-side move and delete, STARTTLS, OAuth SASL), copied into `distro/mail` with SPDX-Snippet tags. Haiku's Mail and Sendan use the same engine.
- **Microsoft through a `graph` add-on** (decision 12). A new `mail_daemon` protocol add-on, R5's own, MIT, in `distro/mail`. It is one add-on with both entry points Haiku defines, `instantiate_inbound_protocol()` and `instantiate_outbound_protocol()` (`headers/os/add-ons/mail_daemon/MailProtocol.h:168-170`), so it is a `BInboundMailProtocol` (`SyncMessages()`, `FetchBody()`, `MarkMessageAsRead()`) and a `BOutboundMailProtocol` (`SendMessages()`) like `imap` and `smtp` are. It writes the same BFS files with the same `MAIL:` attributes: Sendan, Tracker and Haiku Mail cannot tell a Graph account from an IMAP one. Each message is fetched as its MIME source, so `BEmailMessage` reads it as it reads IMAP mail.
- **Where the mail is.** As today: `~/mail/<account>/<folder>/`, one file per message. IMAP folders are folders. Drafts, Sent and Trash map to the server's special folders (`\Drafts`, `\Sent`, `\Trash`, RFC 6154).
- **What counts as deleted** (owner, 24 Dec 2026, [#5878](https://github.com/r5-operating-system/r5os/issues/5878)). While `mail_daemon` runs, it sees what happens to a file: put in R5's Trash or removed, the message goes to the server's Trash (owner, 9 Dec 2026). While it does not run, only a message whose file is in R5's Trash was deleted. The file has to name the UID, the folder and the account. Every other file that is gone is downloaded again. That replaces the rule of 9 December for this case, by which every file that was gone counted as deleted. The cost: a message removed without the Trash, or whose Trash was emptied while `mail_daemon` did not run, comes back. A POP3 server has no Trash and removes for good, so there a message is only deleted after it was seen in R5's Trash and is gone from there too. When in doubt, the server keeps the message.

## Sendan

Main window (`mail-mockup/sendan.html`, decisions 5, 13 to 17):

- **Menu bar:** File, Edit, View, Message, Queries, as Haiku Mail has (`MailWindow.cpp:236-559`).
- **Toolbar:** across the whole width, Haiku Mail's buttons with Haiku's icons and the label beside the icon (`MailWindow.cpp:679-737`). Show icons and labels, icons only, or no toolbar, as in Haiku Mail's settings.
- **Left:** the accounts and their folders in a `BSidebar`, with the unread count. Under them **Queries**: live `BQuery`s that Sendan and Tracker share (Unread mail, From family, With attachments). A new query is made with Tracker's Find window.
- **Middle:** the message list, two lines per message like Tracker shows mail: the sender and the time, then the subject. No preview line. Unread is bold with Haiku's unread mail icon. A paperclip for an attachment, a flag for a flagged one. Roomy or Compact in View. On hover a row shows three buttons: mark read or unread, Reply, Move to Trash. Conversations group a thread (`MAIL:thread`).
- **Right:** the reading pane. The heading is the subject, the sender, the recipients and the time. An HTML message is a white sheet (`BServoView`). Pictures from the internet wait for "Show pictures", shown in a `BNote`. Attachments are chips under the message.
- **Bottom:** a status line with the count of messages and of unread ones.
- **A message in its own window** on a double click, with the same reading pane.

New message (decision 18): a window of its own with only To, Subject and the text. "Cc, Bcc" shows From, Cc and Bcc. To and Cc complete from People (Haiku Mail's `AddressTextControl`). The formatting bar sits above the text from the start: Writan's `BToolButton`s for undo, redo, bold, italic, underline, alignment, lists, picture and highlight; Style and Table are left out. A link button needs a link glyph, which `libr5icons` lacks (finding below). Spelling through `BSpellChecker`. Attachments are a `BCardStrip` under the text with an "Add attachment…" end card. A picture dropped on the text goes into the text where it was dropped, with a card, like one of the picture button; any other file dropped on the window is an attachment. Send offers Send now, Send later, and for a few seconds Undo. The message goes out as `multipart/alternative`, plain text plus HTML.

Sendan's own settings (decision 22): a `BSettingsWindow` like Writan's.

- **Reading:** font, size, mark as read (at once, after 2 seconds, never), colour quoted text, pictures from the internet (when I click Show pictures, always, never), the toolbar.
- **Writing:** send from (the default account), reply from (the default account or the account the mail came to), the signature, the reply line ("On %d, %n wrote:"), spell checking, the encoding, include file attributes.
- **Signatures:** the list of signatures, as Haiku Mail keeps them.

Accounts are not in Sendan's settings. Its "Accounts…" item opens Settings on Online accounts (`r5_settings_open_page("online")`).

## Settings: Online accounts

A page under Accounts, the add-on `settings_online`, id `online`. By the alphabetical rule it comes before Users and Accounts. Subtitle and card: "Mail and other online services". The icon is the Locale globe with People at the lower left, without the wrench (decision 21).

- **Accounts:** a `BCardStrip`, one card per account, with Haiku's E-mail icon (`src/preferences/mail`), the address, and the provider and services in the subtitle ("Microsoft · Mail"). A green dot for signed in. No provider logos (trademarks). The dashed end card is "Add account".
- **Under the strip, for the chosen account:** "Use this account for:" with a check box per service. Now only "Mail, in Sendan", with "Show a notification for new mail" under it. Later storage, sync or VPN add their own line here (decision 20). Then "Account: Microsoft, signed in through the browser on <date>", "Sign in again" and "Remove…" (asks first, and never deletes the mail files).
- **Add account:** `BChoiceCard`s Microsoft (Outlook.com, Hotmail, Microsoft 365), Google (Gmail) and Other account (iCloud, Yahoo, Fastmail, GMX, WEB.DE, any IMAP). Microsoft and Google: "Continue in your browser", and the page waits with Cancel. Gmail by app password and the other providers: address and password with a `BNote` that says where to make an app password. Servers come from the built-in list, then Thunderbird's autoconfig lookup, then a guess (`imap.`, `smtp.`, MX through Haiku's `DNSQuery`). "Server settings…" opens the fields by hand; POP3 is only offered there. Built on 10 Dec 2026 (`distro/settings/OnlinePage.cpp`, `ServerLookup.cpp`). The owner chose the order built-in list, Thunderbird, MX, guess, knowing that Thunderbird's lookup tells Mozilla the mail domain (it is skipped when the built-in list knows the domain). Haiku's list is only in the image account's home, so `AutoConfig.cpp` (R5 snippet) also reads `/boot/system/data/Mail/ProviderInfo`, where the regular image puts it too. Thunderbird's answer is used only with SSL/TLS or STARTTLS. Thunderbird's lookup follows no redirect and reads at most 64 KiB. Servers from the MX record or the guess are not used straight away: the page fills in Server settings with them, says they were guessed, and sends the password only after Add account again, as Thunderbird does (lead review, 10 Dec 2026). Microsoft and Google show "Coming soon" until R5's app is registered and their add-ons exist (owner, 10 Dec 2026). The mail account a password account gets is a `BMailAccountSettings` with `IMAP` (or `POP3`) and `SMTP`, the notifier filter on, and the field `"online account"` with the account id instead of a password: the add-ons take the password from the key store with `r5_online_get_password()`. The first time an add-on or Settings reads the keyring, `keystore_server` asks the person to allow that program, as for every Haiku program. The password is not tried against the server before the account is added; a wrong one shows as mail_daemon's sign-in error.
- The page is not locked: these are the signed-in person's own accounts. A change applies at once. Revert puts back the account list from when the page was opened, but cannot undo a sign-out at the provider. Defaults is gray (no factory setup).

## Online Accounts Kit

The sign-in is needed by Settings, the `imap` and `smtp` add-ons, and later the Cloud Kit. So it goes in a shared library (`AGENTS.md`, LibR5). Approved by the owner on 9 Dec 2026:

- `libr5online.so`, header `<OnlineAccounts.h>`, namespace `BOnlineKit`, source `distro/online`, MIT. Both images.
- `BOnlineAccount`: one account (id, provider, address, display name, services). `InitCheck()`, `status_t` results, archived as a `BMessage`.
- `BOnlineAccountRoster`: the list of accounts, `StartWatching(BMessenger)` for changes, like `BLocaleRoster` and `BMediaRoster`.
- `BSignInRequest`: the sign-in, in the shape of `BAlert`: `Go()` and `Go(BInvoker*)`, the answer as a `BMessage` with the new account id or the error. It opens the browser with `BRoster::Launch()` on the `https` type, listens on `127.0.0.1` on a random port, checks the `state` value, and trades the code for tokens with PKCE.
- `r5_online_get_access_token(accountID, service, BString* token)`: a quiet C call. It gives a token that is still valid, and refreshes it first when it is not. The `imap` and `smtp` add-ons call it before they log in.
- The account list is `~/config/settings/r5-online/accounts` (BMessage, no secrets). Tokens and passwords go in the key store.

Built from what exists, nothing of its own beyond the flow (checked 9 Dec 2026):

| Step | Existing call |
|---|---|
| Open the provider's page in the browser | `BUrl::OpenWithPreferredApplication()` (`Url.h:77`) |
| Wait for the answer on `127.0.0.1` | `BSocket` with `Accept()` (`Socket.h`) |
| Trade the code for tokens, refresh | `BHttpSession`, `BHttpRequest` (netservices2, `headers/private/netservices2`) |
| Read the JSON answer | `BPrivate::BJson::Parse()` into a `BMessage` (`headers/private/shared/Json.h:20`) |
| PKCE verifier and `state` | `BRandom` (`libr5security.so`) |
| PKCE `S256` | SHA-256 from OpenSSL's libcrypto, which `BSecureSocket` already uses. To check: whether R5 has a shared SHA-256 call; libroot's `SHA256.h` is private |
| Keep tokens | `BKeyStore`, `BPasswordKey` (`KeyStore.h`); in memory `BSecureBuffer` (`libr5security.so`) |

Netservices2 and `BJson` are private Haiku headers. A Haiku program like HaikuDepot links them statically; whether `libr5online.so` may do the same, or the HTTP part goes through libcurl (already in R5), is decided in the implementation round and noted in `docs/LIBR5.md`. Decided 9 Dec 2026: netservices (`BHttpRequest` from `libnetservices.a`, as HaikuDepot); see `docs/LIBR5.md`, "Online accounts". The owner approved this API on 9 Dec 2026, and the Settings page as described below.

The calls are checked against the Be Book shape: the nearest Haiku classes are `BAlert` for the request, `BLocaleRoster` for the roster, `find_directory()` for the C call.

## Protocols

| What | Standard | Note |
|---|---|---|
| Fetch | IMAP4rev1 (RFC 3501) with `IDLE` (RFC 2177), `MOVE` (RFC 6851), `UIDPLUS` (RFC 4315), `SPECIAL-USE` (RFC 6154) | Haiku's `imap` add-on has IMAP4rev1; the others are missing (inventory). POP3 stays for Other account only |
| Send | SMTP submission (RFC 6409) on 587 with `STARTTLS` (RFC 3207), or 465 with implicit TLS (RFC 8314) | STARTTLS is missing today |
| Sign in by token | SASL `XOAUTH2` (Google) and `OAUTHBEARER` (RFC 7628) | New in the `imap` and `smtp` add-ons |
| Microsoft | Microsoft Graph mail API over HTTPS, with an OAuth bearer token | The new `graph` add-on (decision 12). What it uses, from general knowledge, to be checked against Microsoft's Graph reference in the implementation round: the mail folders, a delta query per folder to fetch only what changed, a message's MIME source (`$value`), `isRead` and the follow-up flag for read and flag, move and delete, and send with a MIME message. No push: Graph's change notifications need a public web address, so the add-on asks for the delta on the check interval |
| Sign-in flow | OAuth 2.0 authorization code (RFC 6749) with PKCE (RFC 7636) and a loopback redirect for native apps (RFC 8252, section 7.3) | Works for Microsoft and Google. No client secret is kept in R5 |
| Finding servers | The built-in list, Thunderbird's autoconfig (ISPDB) lookup, Haiku's MX lookup | The ISPDB is queried online and not copied into R5 |
| Message format | RFC 5322, MIME (RFC 2045 to 2049), `multipart/alternative` for sending | `BEmailMessage` |

### Reuse for the engine

Microsoft and Gmail speak plain IMAP and SMTP. Only the sign-in differs (a token instead of a password). So there is no protocol per provider to build. Asked by the owner on 9 Dec 2026: is there MIT code to use?

| Piece | Existing code | License | Use |
|---|---|---|---|
| IMAP, SMTP | Haiku's `imap` and `smtp` add-ons (`src/add-ons/mail_daemon`) | MIT | The base. Stays the one engine for Haiku Mail and Sendan |
| OAuth 2.0 with PKCE and the loopback answer | `BHttpSession` (netservices) and `BJson` in Haiku | MIT | A few HTTP requests and JSON. No library needed |
| STARTTLS, `XOAUTH2`, `OAUTHBEARER` | libcurl, already in R5 for Aomi (`docs/AOMI.md:141`) | curl license (MIT-like) | Reference only |
| `IDLE`, `MOVE`, `UIDPLUS` | libetpan | BSD-3-Clause | Reference only |

Proposal: keep Haiku's add-ons and add the missing parts in `distro/mail`. A second mail engine next to `mail_daemon` would break "one engine". The licenses of curl and libetpan above are from memory. They are read from the projects' own license files before any code is taken over (`docs/LICENSING.md`). That curl has no `IDLE` is not checked either.

STARTTLS needs no new call. `BSecureSocket::_SetupConnect()` is protected (`SecureSocket.h:46`), and Haiku's `BProxySecureSocket` already does the same thing: a plain `BSocket::Connect()`, a few lines in the clear, then `_SetupConnect()` (`ProxySecureSocket.cpp:50`, `:73`). The `smtp` and `imap` add-ons get a small subclass in that shape.

### Providers

| Provider | How | Servers | What the person needs | First version |
|---|---|---|---|---|
| Microsoft (Outlook.com, Hotmail, Live, Microsoft 365) | OAuth 2.0, Microsoft Graph (decision 12) | `graph.microsoft.com` over HTTPS | Nothing. Some Microsoft 365 organisations require their administrator to allow the app first | Yes |
| Google (Gmail, Google Workspace) | App password now; OAuth 2.0 (`XOAUTH2`) in test mode | `imap.gmail.com` 993, `smtp.gmail.com` 465 | For the app password: 2-Step Verification on and an app password made in the Google account. OAuth: listed as a tester until the CASA decision (decision 10) | Yes |
| iCloud | App password | `imap.mail.me.com` 993, `smtp.mail.me.com` 587 STARTTLS | Two-factor sign-in on and an app-specific password | Yes |
| Yahoo, AOL | App password | `imap.mail.yahoo.com` 993, `smtp.mail.yahoo.com` 465 (AOL: `imap.aol.com`, `smtp.aol.com`) | An app password from the account's security page | Yes |
| Fastmail | App password | `imap.fastmail.com` 993, `smtp.fastmail.com` 465 | An app password. Fastmail also has JMAP, not used now | Yes |
| GMX, WEB.DE | Password | `imap.gmx.net` / `imap.web.de` 993, `mail.gmx.net` / `smtp.web.de` 587 STARTTLS | IMAP turned on in the web mail settings first (off by default) | Yes |
| Other IMAP | Password | Autoconfig or by hand | Whatever the provider says | Yes |
| Proton | Through Proton Mail Bridge on `127.0.0.1` | Bridge's own IMAP and SMTP ports | A paid Proton plan and Bridge running on the same computer | Later |

Why these: Microsoft and Google are the two largest, and the owner asked for them. iCloud, Yahoo, Fastmail, GMX and WEB.DE (the large German providers) are well known and need nothing new: they are the same IMAP and SMTP with a password, so only a line in the built-in list each. The IMAP work is the same for all of them; Microsoft has its own `graph` add-on (decision 12).

Before the first sign-in works, R5 must register an app with Microsoft (Entra ID, a public client with the loopback redirect, Graph scopes `Mail.ReadWrite`, `Mail.Send`, `offline_access`; more scopes only when a later step needs them, such as `MailboxSettings.ReadWrite` for automatic replies) and with Google (a Cloud project in test mode, scope `https://mail.google.com/`). That registration is the owner's step, with an R5 project account, not a personal one. The client ids are written in the library. They are not secrets (a public client with PKCE).

### Google's check (CASA)

Google calls full mail access (`https://mail.google.com/`) a restricted scope. An app that asks for it for anyone outside its testers needs Google's verification plus a yearly security assessment by an approved lab (CASA), which costs money every year. Until then Google allows at most 100 test users, who see an "unverified app" warning. On 23 Nov 2026 the owner chose no paid CASA for the Cloud Kit. So, decision 10: Gmail works for everyone with an app password, Sign in with Google stays in test mode, and the owner decides about CASA before a release. Limit: Google may stop app passwords one day. That would make CASA the only way, and the decision comes back.

### Proton

Proton encrypts mail end to end and has no IMAP of its own. A desktop mail program reaches Proton only through **Proton Mail Bridge**, Proton's own program. Bridge signs in to Proton, decrypts on the computer and offers IMAP and SMTP on `127.0.0.1`.

- **License:** GPL-3.0 (the `proton-bridge` repository on GitHub; whether `-only` or `-or-later` is read from the file headers before any port). As a separate program that Sendan talks to over IMAP, it does not touch Sendan's MIT license. A shipped Bridge brings the GPL source offer (`docs/LICENSING.md`).
- **A separate program:** written in Go, with a Qt window or a command line mode. It keeps its own vault and asks the system's keychain for the vault key.
- **Runs on R5?** No. Proton ships it for Windows, macOS and Linux only. A port needs Go on R5 (Haiku has a Go port, its age and completeness are not checked here), Bridge's Go libraries, its use of cgo, and a keychain back end (R5's key store would be a new back end). It is not checked how much of that works.
- **Paid only:** Bridge works only with a paid Proton plan.
- **Alternatives:** none that are honest. Running Bridge on another computer and reaching it over the network sends decrypted mail over the LAN; not recommended.

Decision 3: Proton is a later step. That step starts with a check (does Go and Bridge build on R5, which license line, which keychain), reported to the owner before any port.

## Secrets

- Tokens (the refresh token, the current access token and its end time) and passwords go in `BKeyStore`, keyring `Online accounts`, one `BPasswordKey` per account with the account id as the identifier. R5's key store is encrypted with the sign-in password (`distro/keystore`). In Try R5 it is in memory only, and Sign in already says so.
- Only `libr5online.so` reads them, inside the process that asks: Settings, `mail_daemon`. The key store's "may this application use this key?" protects them from other programs.
- The XOR password of Haiku's mail settings (`crypt.cpp`) is not used for new accounts. An existing Haiku mail account is moved: the first start of `mail_daemon` after the change moves the password to the key store and removes it from the account file. That code goes in `distro/mail` with SPDX-Snippet tags.
- No token, password, authorization code or PKCE verifier in a log, in argv, in a URL other than the provider's own, or in What's new. The loopback answer page says only "You can close this tab".
- Remove an account: the keys are removed. When the provider offers a revoke address, the token is revoked there too.

## HTML mail

Decision 6. The reading pane holds a `BServoView` for an HTML part and a `BTextView` for plain text.

- **One engine per program** (R5Book, `servo-view.html`). Sendan runs Servo on a thread of its own, as Aomi does, so the main window and separate message windows share it.
- **Scripts off.** Servo must run no script in a message. If `libr5servo.so` has no switch for that, it is added in servo-haiku first (a new call at the end of `r5_servo_abi.h`, MIT, with a `WHY`).
- **No network of its own.** Every load goes through Sendan: `cid:` pictures are answered from the message's own parts, everything else is refused until "Show pictures". Then it fetches only pictures (no CSS, no fonts, no frames). Links open in the browser, never in the pane. This needs a load hook in servo-haiku if `r5_servo_abi.h` lacks one.
- **No forms, no frames.** Forms are shown but do not submit. Frames and `<object>` are refused.
- **Without Servo:** when `libr5servo.so` is missing, or does not start, the pane converts the HTML to plain text (as Haiku's Mail does) and says "Shown as plain text" with no error. A setting "Always show plain text" is in Sendan's own settings.
- **Light and dark:** `SetColorScheme(dark)`. A message with its own colours keeps them on a white sheet, like the Writan page.
- **Cost:** Servo draws with Zink on the GPU or on Lavapipe. Without a GPU the first HTML message after start takes longer (shaders, R5Book). Plain text never starts Servo.

## Notifications and the Deskbar

- The `notifier` filter of `mail_daemon` sends the notification: sender and subject, Sendan's icon, a click opens that message in Sendan (`BNotification::SetOnClickApp`, `SetOnClickFile`). Several messages at once become one notification ("5 new messages"). The filter is copied into `distro/mail` for the click and the per-account switch.
- The unread count is on Sendan's Deskbar icon when Sendan runs, and on `mail_daemon`'s Deskbar view when it does not (both from the same query, `MAIL:status == New`).
- Notifications per account are switched on the Online accounts page. The general on and off and the look stay on the Notifications page.

## The window look

Taken from the code, not from older screenshots (owner, 9 Dec 2026). R5 and R5 Modern are the default themes; Classic (Haiku) exists but is not the default (`Themes.cpp:368-395`).

- **R5:** the R5 frame (`R5Decorator`, yellow Haiku tab, 1 px line) and `R5ControlLook`, light palette `DesktopSettings.cpp:127-156`, tab `#ffcb00` (`InterfaceDefs.cpp:81`). Manrope 12.
- **R5 Modern:** `R5ModernDecorator`, window radius 18, tab card. Buttons and fields 7, boxes and cards 8.
- **Dark:** the colours of `Themes.cpp:208-230`.
- **Glass (decision 16):** only with a GPU and frosted glass on (`docs/APPEARANCE-KIT.md`): the frame and the toolbar. The folder column, the list, the reading pane, the compose window and Settings are opaque. Without a GPU everything is opaque with the same layout.
- **Icons:** Haiku's own icons (mail, folders, queries, toolbar) and `libr5icons` line glyphs for the formatting bar.

### Findings from round 2

- `BCardStrip` draws its cards with the same corner in every look (`CardStrip.cpp:850`). Under R5 Modern it should be 8, like `BChoiceCard` (`ChoiceCard.cpp:533`). That fixes Game controllers too. A libr5ui change for the implementation round.
- `libr5icons` has no link glyph (`R5Icons.h:110-172`). One is added at the end of the enum, with a line in `docs/ICONS.md`.
- The Send icon gets a new design later, as an issue of its own (decision 19).
- The Online accounts icon without the wrench (decision 21) is an exception to the wrench rule in `AGENTS.md`. Recording it there is the owner's call.
- Disagreements reported to the owner, where the code was chosen: the dark colours (`THEMING.md:252-256` against `Themes.cpp:208-230`), the R5 light selection (grey in the docs and a comment at `Themes.cpp:305`, the accent in `Themes.cpp:327` and `DesktopSettings.cpp:144`), and `LOOK.md:20` "no compositor" against the compositor and glass.

## Licensing

- Sendan, `libr5online.so` and the Settings page: R5 code, MIT with SPDX.
- Changed Haiku files (`mail_daemon` add-ons, `libmail`, `notifier`): copied into `distro/mail` with their MIT header kept and the R5 parts in SPDX-Snippet tags.
- Servo: already in R5 (MPL-2.0 and its crates, `docs/LICENSING.md`). Sendan loads it with `dlopen()` like Aomi; a change in servo-haiku stays there.
- Proton Mail Bridge: GPL-3.0, not shipped in the first version. If it is ported later: a separate package with its own license and source offer.
- Provider names appear in text only. No provider logos.

## Feature parity with Mail for Windows

The owner, 9 Dec 2026: Sendan should in the end do what Mail for Windows does. Windows Mail and Calendar stopped working on 31 Dec 2024, and the new Outlook for Windows replaced it ([Microsoft support](https://support.microsoft.com/office/windows-mail-calendar-and-people-are-becoming-outlook-773ecb94-5b16-4155-96e1-bc9afdc08e31)). So the bar is the new Outlook's mail part. Pin, Snooze, Sweep and Schedule send come from Microsoft's pages ([getting started](https://support.microsoft.com/en-au/outlook/getting-started-with-the-new-outlook-for-windows), [15 productivity features](https://techcommunity.microsoft.com/blog/outlook/15-productivity-features-in-the-new-outlook-for-windows/4522796)). The other rows are general knowledge of these programs, not checked against a source in this round.

"Engine" says what R5 has today. The column "Sendan" is the owner's choice of 9 Dec 2026.

| Feature | Engine today | Sendan |
|---|---|---|
| Several accounts, one window, unified view | Folders per account, queries (`E-mail.h`) | First version (Queries) |
| Search | `BQuery` on indexed `MAIL:` attributes | First version |
| Folders, move, delete, junk | IMAP move and delete are TODOs (inventory) | First version, after the engine round |
| Read and unread | `MAIL:read` | First version |
| Hover actions on a message | Nothing needed | First version (decided) |
| Formatted compose, attachments, signatures | `BEmailMessage`, Haiku Mail's signatures | First version (decided) |
| Notifications per account | `notifier` filter | First version (decided) |
| Dark mode, print | R5 dark palette; Haiku Mail prints | First version |
| Offline reading | Every message is a file on BFS | First version, comes free |
| Contacts while typing | People files | First version |
| Conversation view (threads) | `MAIL:thread` (`E-mail.h:34`), written by libmail (`MailMessage.cpp:822`, `HaikuMailFormatFilter.cpp:160`) and searched by Haiku Mail (`MailWindow.cpp:1853`) | First version (owner, 9 Dec 2026) |
| Flag | Exists: `MAIL:status` "Starred" is kept in step with the server's `\Flagged` (`IMAPFolder.cpp:639-670`). Limit: one status value, so a flagged message that was answered reads as "Answered" (`:644-647`) | First version, no new attribute. The engine round keeps the flag after a reply |
| Pin to the top | No attribute | Later |
| Snooze | No attribute, nothing that brings a message back | Later |
| Schedule send | `B_MAIL_PENDING` (`E-mail.h:50`) has no send time | First version: a time attribute, `mail_daemon` sends at that time (only while the computer is on) |
| Undo send | `BEmailMessage::Send(false)` queues the message as pending (`MailMessage.h:119`, `E-mail.h:50`); `BMailDaemon::SendQueuedMail()` sends the queue | First version: Sendan queues, waits a few seconds, then asks `mail_daemon` to send. Undo removes the queued file. No engine change |
| Rules, Sweep | `match_header` filter, no editor | Later, own GitHub issue |
| Focused Inbox | Sorting by Microsoft for its own accounts; Graph exposes it | Not proposed. Possible for Microsoft accounts through the `graph` add-on |
| Automatic replies (out of office) | IMAP has none; Sieve `vacation` (RFC 5230); Graph's mailbox settings for Microsoft | Not proposed |
| Read receipts | RFC 8098, not in Haiku Mail | First version: ask for one and answer one |
| Calendar, tasks, Copilot, translation | None | Out of scope |

## Out of scope

- Calendar, contacts sync, tasks (Exchange ActiveSync, EWS, Microsoft Graph, CalDAV, CardDAV).
- JMAP, Exchange EWS and ActiveSync. Microsoft goes through Graph (decision 12), everyone else through IMAP and SMTP.
- OpenPGP and S/MIME encryption and signing.
- Proton in the first version (later step, see "Proton").
- Server-side rules and filters; Sendan has no rules editor in the first version (the `match_header` filter stays).
- A mail import from other programs (mbox, Outlook PST).
- Changes to Haiku's Mail program beyond what the shared engine fixes give it.
- Any implementation before the owner approves this document and the mockup.

## Steps after approval

The rounds are proposed, not planned on the roadmap (`roadmap-only-on-request`).

1. **Engine:** STARTTLS, IDLE, server-side move and delete, SASL `XOAUTH2` and `OAUTHBEARER`, the password move to the key store, and the new `graph` add-on for Microsoft. In `distro/mail`. Tested in QEMU with a local IMAP server and in VirtualBox against real accounts.
2. **Online Accounts Kit and the Settings page:** `libr5online.so`, `settings_online`, the app registrations (the owner's step).
3. **Sendan:** the window, compose, notifications, the default for `text/x-email` and `mailto:`.
4. **Servo locked down:** the script switch and the load hook in servo-haiku, then HTML in the pane.
5. **Later:** CASA decision, Proton check, the Cloud Kit on the same accounts.
