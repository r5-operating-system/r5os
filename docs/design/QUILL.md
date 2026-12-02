<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5OS Contributors -->

# Quill: the R5 word processor

Design only, 2 Dec 2026. Nothing is built. Building waits for the owner's explicit go. The mockup is `quill-mockup/`.

R5 has StyledEdit (too simple) and can run LibreOffice (not native). Quill sits between them: a native R5 program in C++ on the Be API, MIT, owned and developed by R5. It is not a port of WordCraft, AbiWord or LibreOffice. It starts at about the level of AbiWord and grows from there.

## Owner's choices (2 Dec 2026)

| Question | Choice |
|---|---|
| Name | **Quill** |
| Where formatting lives | **One toolbar row and a side panel** that opens and closes. No ribbon |
| More than one document | **One window per document**, the BeOS way, like StyledEdit. Tracker and Deskbar show each document on its own |
| Text layout | **R5's own layout on HarfBuzz and ICU**, drawn with the normal Be drawing calls. No second Skia build |

## The window

- **Frame.** The R5 frame from the decorator: yellow tab with the document name, close box and zoom box, 1 px line. Quill draws no frame of its own.
- **Menu bar** (`BMenuBar`): File, Edit, View, Insert, Format, Table, Tools, Help. Every command is in a menu with its Command shortcut, including the ones on the toolbar.
- **Toolbar**, one row: undo, redo; paragraph style, font, size; bold, italic, underline, text colour, highlight; alignment (one segmented control); bulleted and numbered list; insert table, insert image; then at the right, find and the panel button. Every control is 28 high at font size 12 and scales with the font.
- **Ruler** over the page: the margins, the first-line and left indent, and tab stops, all draggable.
- **Page view.** Pages on a canvas, one under the other, with header, footer and page number. Zoom from the status line or View (Command + and −).
- **Side panel**, 280 wide, opened and closed with the panel button or View. Four tabs in one segmented control: **Styles** (the paragraph and character styles, each one shown in its own look), **Text** (character and paragraph), **Page** (size, orientation, margins, header and footer, page numbers), and a fourth tab that follows the selection: **Table** or **Image**. It is gray when neither is selected. Forms follow `docs/STYLE.md`: labels right-aligned, one line per field, bold box titles.
- **Find and replace** is a bar under the toolbar (Command-F), not a window: find, previous, next, replace, replace all, Match case, Whole words, and the hit count in the field. Every hit is marked on the page; the current one is darker.
- **Status line**: page, word count, language, and the zoom slider.
- **Spelling**: a wavy red line under a word; the context menu offers the suggestions, Add to dictionary and Ignore.

## Look

- **Colours** come only from the theme (`ui_color()`, `docs/design/THEMING.md`): R5 Modern light and dark, the accent, the control look. Quill has no colours of its own in the chrome.
- **Glass.** `BAppearanceKit::set_window_glass(this, true)`. The menu bar, toolbar, ruler, side panel and status line draw with `B_OP_ALPHA`, so the blur shows through in the GPU mode with frosted glass on. In the CPU mode, Safe mode, or with glass off, they are the flat theme panel, with no blur and no shadow. Quill listens to `B_WINDOW_EFFECTS_CHANGED`.
- **The page is never glass.** It is white paper in the document's own colours in every mode, also in dark mode, so what you see is what prints. The canvas around it follows the theme (light gray, or near-black in dark mode).
- **Icons.** Haiku vector icons where Haiku has one; otherwise line glyphs in `libr5icons` (`r5_glyph_draw()`), added at the end of the glyph enum with a line in `docs/ICONS.md`: undo, redo, align (4), bulleted list, numbered list, table, image, highlight, panel. B, I, U and A are letters in the document font.

## Features, first version

Pages with size, orientation and margins; paragraph and character styles; fonts and sizes; bold, italic, underline, strikeout, superscript and subscript; text colour and highlight; alignment, line spacing, space before and after, indents; bulleted and numbered lists with levels; tables (insert, rows and columns, merge and split, header row, borders, shading); images (inline or wrapped, size, caption, alt text); headers and footers; page numbers ("Page 1", "Page 1 of 3", start at); page breaks; find and replace; spell check; undo and redo without a limit; zoom; print and Save as PDF; word count.

Files: `.docx` read and write (the main format), `.odt` read and write, `.rtf` and plain text read and write. A file Quill cannot fully keep (tracked changes, comments, fields it does not know, SmartArt) opens with a `BNote` at the top of the page that says what will be lost if it is saved in that format.

Later, not in the first version: tracked changes and comments, footnotes, a table of contents, columns, mail merge, equations.

## Building blocks

| Piece | Uses | New |
|---|---|---|
| Window, menus, shortcuts | `BApplication`, `BWindow`, `BMenuBar`, `BPopUpMenu` | |
| Glass and fallback | `set_window_glass()`, `window_effects_active()`, `B_WINDOW_EFFECTS_CHANGED` (libr5ui) | |
| Toolbar | `BButton` with `r5_button_set_icon()`, `BMenuField`, `BPopUpMenu` | a segmented control in the toolbar (Haiku has none; Settings' Theme page has one to reuse if it is shared) |
| Side panel | `BCardLayout` for the tabs, `BListView` for styles, `BColorDots` and `BColorPicker` (libr5ui), `BTextControl`, `BCheckBox`, `BMenuField`, `BNote` | the panel itself |
| Ruler | | new view |
| Page view and text layout | HarfBuzz for shaping, ICU for line and word breaks and bidi, `BFont` and `BView::DrawString(…, escapements)` to draw. `BTextView` is too simple for pages and tables | layout engine, page view |
| Document model, undo and redo | | new: a tree of sections, paragraphs, runs, tables and images, with styles; every change is a command, so undo is unlimited |
| Images | Translation Kit (`BTranslationUtils::GetBitmap()`), so every format R5 can open | |
| `.docx`, `.odt` | pugixml (MIT) for the XML, a zip library (to choose: see below) | Quill's own reader and writer |
| `.rtf`, plain text | Haiku's RTF translator code (MIT) as the reference for reading | Quill's writer |
| Spell check | Hunspell's documented dictionary format (`.aff` and `.dic`) | Quill's own MIT checker that reads those dictionaries, the underline and the suggestions menu |
| Print and Save as PDF | `BPrintJob`, the "Save as PDF" printer (`distro/print/pdfwriter`) | the page view draws each page into the print job |
| File dialogs, alerts | `BFilePanel`, `BAlert`, `BNotification` | |

Nothing in the list needs a new shared function now. If a second program needs the ruler, the segmented control or the layout engine, it moves to `libr5ui` (or a new library) with a fixed ABI, per `AGENTS.md`, LibR5.

## What was checked, and the gaps

- **SkParagraph is not available.** R5's Skia is built only for app_server, linked statically, without SkParagraph, SkShaper, SkUnicode, HarfBuzz or ICU (`docs/APP-SERVER-GPU-DRAWING.md`, Q1). A program cannot use it. Hence the owner's choice of an own layout on HarfBuzz.
- **HarfBuzz 14.2.0 (MIT), ICU 74 (Unicode licence) and gcc 13.3** are in the Haiku package repository the build uses. C++20 builds.
- **DuckX** (MIT, "Copyright (c) 2019 AMIR"): reads and writes paragraphs and runs. Its README names no styles, tables, images, headers or footers. Too thin to build on; useful as a reading example.
- **minidocx** (MIT, "Copyright (c) 2022-2025 Xie Zequn", C++20): sections, paragraphs, rich text, tables, pictures, styles and lists, but **write only**, and the README says 1.0 is in beta and not for production. Not used as a dependency; Quill writes its own `.docx`, so reading and writing share one model.
- **Save as PDF draws no underline or strikeout** (`distro/print/pdfwriter/README.R5.md`). A word processor needs both. This must be fixed in PDF Writer before Quill ships; it is part of Quill's first step, not a separate project.
- **Hunspell itself is not used.** It is under MPL-1.1, GPL-2.0-or-later or LGPL-2.1-or-later. Quill gets its own MIT checker that reads the documented Hunspell dictionary format instead, so no Hunspell code is linked. The dictionaries are data with licences of their own (English from SCOWL, Dutch from OpenTaal; to be confirmed per language). Report the dictionaries before step 4.
- **The zip library** is not chosen yet. Candidates are zlib's own minizip (Zlib) or kuba--/zip (to be checked). Report before step 3.

## Public specifications

Most of Quill is built from free, public specifications, written into R5's own MIT code. Quill reads specifications, not other programs' code: no code from LibreOffice, AbiWord, Hunspell or another GPL, LGPL or MPL project is read or copied (clean room, as for the CS35L41 driver).

| Area | Specification |
|---|---|
| `.docx` | ECMA-376 / ISO/IEC 29500 (Office Open XML), and Microsoft's own notes on where Word differs from it: [MS-OI29500] and [MS-DOCX], under the Microsoft Open Specification Promise |
| `.odt` | OASIS OpenDocument 1.3 / ISO/IEC 26300 |
| `.rtf` | Microsoft Rich Text Format 1.9.1 |
| PDF | ISO 32000-2 (PDF 2.0), for the PDF Writer fix |
| Line breaks, bidirectional text, words | Unicode UAX #14, UAX #9 and UAX #29, as implemented by ICU |
| Paragraph line breaking | Knuth and Plass, "Breaking Paragraphs into Lines" (1981) |
| Hyphenation | Liang's algorithm with the hyph-utf8 patterns; each language's patterns keep their own licence, reported before use |
| Fonts | OpenType, as implemented by HarfBuzz |
| Spell check | The Hunspell dictionary format (`hunspell(5)`) |

What no specification gives:

- The document model, the page and table layout, and the whole interface are R5's own design.
- Word has compatibility settings that are documented only by name, and its exact line breaking and table sizing are not specified. A `.docx` keeps its content and structure, but does not always match Word to the pixel. A set of test files saved by Word and LibreOffice decides what is good enough.

## Rounds (owner, 2 Dec 2026)

Four rounds, in this order. Each round is one branch and one pull request, and ends in a Quill that can be used. Each round starts only after the owner's explicit go.

1. **Base.** PDF Writer draws underline and strikeout. The Quill window as in the mockup: menu bar, toolbar, ruler, side panel (Text and Page), the document model with unlimited undo, the page view with margins, and the layout on HarfBuzz and ICU. Fonts, bold, italic, underline, colour, alignment, zoom, print and Save as PDF. Plain text and `.rtf` in and out.
2. **Structure, tables and images.** Paragraph and character styles (the Styles tab), bulleted and numbered lists, headers and footers, page numbers, find and replace. Tables and images, with the Table and Image tabs of the side panel.
3. **Word.** `.docx` read and write (with the zip report), covering everything from rounds 1 and 2. Tested with files saved by Word and LibreOffice.
4. **Language and finish.** Spell check (English and Dutch first, with the dictionary report), hyphenation, `.odt` read and write. A pass in light and dark, with and without the GPU, at font size 12; an R5Book page; What's new; Quill in the regular image only (owner, 2 Dec 2026); the minimum image stays without it, and its users can install Quill as a package from Appsolutely.

Each round is built with `scripts/build-locked.sh` and checked once at the end in VirtualBox. Tests: a set of `.docx` files from Word and LibreOffice opened, saved and opened again, compared by text and structure; layout tests per script (Latin, Arabic, Hebrew, CJK) at fixed sizes.
