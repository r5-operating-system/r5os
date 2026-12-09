<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Sendan mockup (9 Dec 2026, round 2)

The design is `../MAIL.md`. It covers Sendan, R5's mail program, and the Online accounts page in Settings, shown on a 1280 by 800 screen. The look follows the code, not older screenshots (`../MAIL.md`, "The window look").

| File | What it shows |
|---|---|
| `sendan.html` | The bar at the top picks the scene, the theme, the mode, GPU or not, the list density, and whether notes are shown |
| `list-options.html` | The four message-list options A to D that the owner chose from (A was chosen), under R5 and R5 Modern, with and without hover |
| `sendan-icon.svg`, `sendan-icon-flat.svg` | Sendan's app icon (decision 25): the icon, and the flat design with the perspective matrix. GPL-3.0-or-later, like Writan's icon |
| `haiku-icons/` | Haiku's own icons, converted from their HVIF source to SVG for the mockup. Each file names its source in a comment |

## Scenes in `sendan.html`

| Scene | What it shows |
|---|---|
| HTML mail | The main window with an HTML message on a white sheet, internet pictures held back |
| Plain text | The same window with a plain-text message |
| New message | The minimal compose window, with Cc and Bcc behind a button, the formatting bar and the attachment strip |
| Settings: Online accounts | The Settings page with the account cards and "Use this account for" |
| Add account | The same page while adding an account: Microsoft, Google, Other account |
| Sendan settings: Reading, Writing | Sendan's own settings window |

The toggles are Theme (R5, R5 Modern), Mode (Light, Dark), GPU (Glass, No GPU), List (Roomy, Compact) and Notes or Clean. A hash opens a state directly, for example `sendan.html#settings-modern-dark-flat-clean` or `sendan.html#prefswrite-clean`.

## Notes

- With a GPU only the frame and the toolbar are glass. The folder column, the list, the reading pane, the compose window and Settings are opaque in every mode. Without a GPU everything is opaque with the same layout.
- The HTML message is a white sheet in every mode, like the Writan page.
- No provider logos. The account cards use Haiku's E-mail icon and the provider's name in text.
- The Settings icons come from `../settings-mockup/icons/`. The formatting bar uses the `libr5icons` glyph shapes; the link button is a stand-in, because that glyph does not exist yet.
- The people, addresses and messages are made up.
- The desktop is `distro/artwork/r5-wallpaper.jpg`. The page opens in a browser without a server. Manrope and Source Serif 4 load from Google Fonts.
