<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Sendan mockup (9 Dec 2026)

The design is `../MAIL.md`. Sendan, R5's mail program, and the Online accounts page in Settings, on a 1280 by 800 screen.

| File | What it shows |
|---|---|
| `sendan.html` | The bar at the top picks the scene (Inbox, HTML mail, New message, Settings: Online accounts, Add account, Sign in), Light or Dark, Glass (GPU) or No GPU, and Notes or Clean. A hash opens a state directly, for example `sendan.html#html-dark-flat-clean` |

- The frame is the R5 frame: yellow Haiku tab with close and zoom box, 1 px line. Colours are R5 Modern light (A1) and dark (A2) from `../THEMING.md`.
- With a GPU only Sendan's folder column and toolbar are glass. The message list, the reading pane, the compose window and Settings are opaque in every mode. Without a GPU everything is opaque with the same layout.
- The HTML message is a white sheet in every mode, like the Writan page.
- No provider logos: the cards use generic line pictures and the provider's name in text.
- Icons are line stand-ins; the real windows use Haiku icons and `libr5icons` glyphs.
- The people, addresses and messages are made up.
- The desktop is `distro/artwork/r5-wallpaper.jpg`. The page opens in a browser without a server; Manrope and Source Serif 4 load from Google Fonts.
