<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5OS Contributors -->

# Writan: the R5 word processor

**Built** (`distro/apps/writan`); `docs/WRITAN.md` says how it works. This is the design of 2 Dec 2026. The mockup is `writan-mockup/`.

R5 has StyledEdit (too simple) and can run LibreOffice (not native). Writan sits between them: a native R5 program in C++ on the Be API, MIT, owned and developed by R5. It is not a port of WordCraft, AbiWord or LibreOffice. It starts at about the level of AbiWord and grows from there.

## Owner's choices (2 Dec 2026)

| Question | Choice |
|---|---|
| Name | **Writan** |
| Where formatting lives | **One toolbar row and a side panel** that opens and closes. No ribbon |
| More than one document | **One window per document**, the BeOS way, like StyledEdit. Tracker and Deskbar show each document on its own |
| Text layout | **R5's own layout on HarfBuzz and ICU**, drawn with the normal Be drawing calls. No second Skia build |
| File formats | **Translators in the Translation Kit**, one add-on per format, like the JPEG and PNG translators |
| Document model | **A new kit, the Document Kit** (`libr5doc.so`, namespace `BDocumentKit`, MIT), shared by Writan and the translators |

## The window

- **Frame.** The R5 frame from the decorator: yellow tab with the document name, close box and zoom box, 1 px line. Writan draws no frame of its own.
- **Menu bar** (`BMenuBar`): File, Edit, View, Insert, Format, Table, Tools, Help. Every command is in a menu with its Command shortcut, including the ones on the toolbar.
- **Toolbar**, one row: undo, redo; paragraph style, font, size; bold, italic, underline, text colour, highlight; alignment (one segmented control); bulleted and numbered list; insert table, insert image; then at the right, find and the panel button. Every control is 28 high at font size 12 and scales with the font.
- **Ruler** over the page: the margins, the first-line and left indent, and tab stops, all draggable.
- **Page view.** Pages on a canvas, one under the other, with header, footer and page number. Zoom from the status line or View (Command + and −).
- **Side panel**, 280 wide, opened and closed with the panel button or View. Four tabs in one segmented control: **Styles** (the paragraph and character styles, each one shown in its own look), **Text** (character and paragraph), **Page** (size, orientation, margins, header and footer, page numbers), and a fourth tab that follows the selection: **Table** or **Image**. It is gray when neither is selected. Forms follow `docs/STYLE.md`: labels right-aligned, one line per field, bold box titles.
- **Find and replace** is a bar under the toolbar (Command-F), not a window: find, previous, next, replace, replace all, Match case, Whole words, and the hit count in the field. Every hit is marked on the page; the current one is darker.
- **Status line**: page, word count, language, and the zoom slider.
- **Writan settings** (Command-comma): its own window in the frame of R5's Settings, like Aomi's settings window: the pages in a list on the left, the page heading, the page, and Revert and Defaults at the bottom. A change applies at once, without Save. No preferences wrench on the icons (that is only for the Settings application). Pages: General (page size A4 or Letter, units, default font and size) and Files (default format, autosave).
- **About Writan** (Help): a small window as polished as the header card of About R5: Writan's icon, the name, the version, one line on what Writan is, the licence, and the credits for HarfBuzz and ICU, on the theme colours, with glass in the GPU mode. Not a web page.
- Both windows are drawn in the mockup before they are built.
- **Spelling**: a wavy red line under a word; the context menu offers the suggestions, Add to dictionary and Ignore.

## Look

- **Colours** come only from the theme (`ui_color()`, `docs/design/THEMING.md`): R5 Modern light and dark, the accent, the control look. Writan has no colours of its own in the chrome.
- **Glass.** `BAppearanceKit::set_window_glass(this, true)`. The menu bar, toolbar, ruler, side panel and status line draw with `B_OP_ALPHA`, so the blur shows through in the GPU mode with frosted glass on. In the CPU mode, Safe mode, or with glass off, they are the flat theme panel, with no blur and no shadow. Writan listens to `B_WINDOW_EFFECTS_CHANGED`.
- **The page is never glass.** It is white paper in the document's own colours in every mode, also in dark mode, so what you see is what prints. The canvas around it follows the theme (light gray, or near-black in dark mode).
- **Icons.** Haiku vector icons where Haiku has one; otherwise line glyphs in `libr5icons` (`r5_glyph_draw()`), added at the end of the glyph enum with a line in `docs/ICONS.md`: undo, redo, align (4), bulleted list, numbered list, table, image, highlight, panel. B, I, U and A are letters in the document font.
- **Document icons** (owner, 2 Dec 2026): Haiku's own PDF document icon without its PDF flag, with a level label at the lower right that names the format in white on a colour: DOCX blue, ODT green, RTF purple, TXT grey. At 16 px only the colour shows. Sketch: `writan-mockup/writan-icons.html`. Haiku's own `.docx` and `.odt` icons (with a flag) were judged unclear and are replaced for these types.
- **App icon** (owner, 20 Dec 2026): a thick writing pad of white sheets lying on Haiku's floor axes, text lines along the right axis, a blue fountain pen with a gold nib and cap raised from the pad at 45 degrees, the black Haiku outline round the pad and the pen, and a shadow on the floor straight to the right. It replaces the tile below, which did not follow R5's icon rule (`docs/design/ICON-PERSPECTIVE.md`, conflict C1; the design rounds are in section 10). `scripts/generate-writan-icon.py` writes it; MIT, since it has no pebble colours.
- **Earlier app icon** (owner's choice, 4 Dec 2026, replaced 20 Dec 2026, when Quill became Writan): a white tile in perspective with one text bar in the R5 pebble colours, its shadow to the lower left, at every size. No black Haiku outline. On the way the owner first chose the word "Writan" in Manrope beside the bar from 48 pixels up, then kept the bar alone after seeing the small version on screen. Files: `distro/artwork/writan-icon.svg` and `writan-icon-flat.svg` (the flat design with the perspective matrix), GPL-3.0-or-later because of the pebble colours, made by `scripts/build_writan_svg.py`. The HVIF keeps the flat paths with HVIF's perspective transformer. Rejected on the way: pens, pages and quills, a sealed letter, an owl, a chisel. The earlier icon (2 Dec 2026, two sheets with a white Q) is in `writan-mockup/writan-app-icon.svg` for the record.

## Features, first version

Pages with size, orientation and margins; paragraph and character styles; fonts and sizes; bold, italic, underline, strikeout, superscript and subscript; text colour and highlight; alignment, line spacing, space before and after, indents; bulleted and numbered lists with levels; tables (insert, rows and columns, merge and split, header row, borders, shading); images (inline or wrapped, size, caption, alt text); headers and footers; page numbers ("Page 1", "Page 1 of 3", start at); page breaks; find and replace; spell check; undo and redo without a limit; zoom; print and Save as PDF; word count.

Files: `.docx` read and write (the main format), `.odt` read and write, `.rtf` and plain text read and write. A file Writan cannot fully keep (tracked changes, comments, fields it does not know, SmartArt) opens with a `BNote` at the top of the page that says what will be lost if it is saved in that format.

Later, not in the first version: mail merge, equations. Tracked changes and comments are round 6 (see "Rounds").

## File formats (owner, 2 Dec 2026)

The BeOS way, as Haiku does it for pictures: every image translator turns its format into one base format (the bitmap) and back. Haiku's base format for text, `B_STYLED_TEXT_FORMAT`, only knows text with fonts and colours: no pages, tables, images or styles. So R5 adds:

- **An R5 base format for documents** in the Translation Kit, with its own type code and MIME type. It is a fixed contract from the first release: versioned, with new fields only added, never changed.
- **The Document Kit**, `libr5doc.so`, namespace `BDocumentKit`, MIT, in the style of the other R5 kits (`docs/LIBR5.md`, R5Book). It holds the document model (sections, paragraphs, runs, styles, lists, tables, images, headers and footers) and reads and writes the base format. Writan and every translator link it; other programs may too. As an R5 library it follows the LibR5 rules (both images, fixed ABI, documented in `docs/LIBR5.md` and an R5Book page).
- **One translator add-on per format**, in `/system/add-ons/Translators`: DOCX, ODT, RTF and plain text. Each one translates between its format and the R5 base format. Each one also offers `B_STYLED_TEXT_FORMAT`, so StyledEdit and any other Haiku program open a `.docx` as text with basic formatting, without knowing about Writan. Haiku's own RTF and plain-text translators (MIT) are copied into `distro/` and extended, per `AGENTS.md`.
- **Writan** opens and saves only through `BTranslatorRoster`. A new format later is a new add-on, with no change to Writan.
- **A few first, more when needed** (owner, 2 Dec 2026). The first four are plain text, RTF, DOCX and ODT. More formats (for example Markdown, HTML, or older Word and WordPerfect files) are added one add-on at a time, when there is a need. The base format grows the same way: a new field is added at the end, and an older translator keeps working.

## The BeOS way (owner, 2 Dec 2026)

Chosen by the owner:

- **Attributes and queries.** A document carries its facts as BFS attributes: title, author, pages, words, language and status. Tracker shows them as columns, and a query finds documents by them ("every report by one author longer than ten pages"). Writan writes them on save. Every translator fills them when it reads, so a `.docx` from Word gets them too. The attribute names and the MIME type with its attribute list are part of the base format contract.
- **Spelling for the whole system.** Spell check is a shared kit, not part of Writan: an R5 library (MIT, name proposed in round 5), with an R5Book page, that any text field can use. StyledEdit and Mail move onto it later, in their own change (#4803). It reads the Hunspell dictionary format (see "Public specifications").
- **Previews in Tracker.** A translator also offers a picture of page 1, so Tracker shows a document with a small preview, as it does for pictures. Haiku's Tracker makes thumbnails only for pictures now; check its thumbnail code first and report what has to change.

Not now (owner): scripting with `hey`.

Done without asking, because a tidy Haiku program does them: Deskbar's Recent documents (`be_roster->AddToRecentDocuments()`), a message when the file changes outside Writan (node monitoring), `.docx` and `.odt` recognised without an extension (MIME sniffer rules), and the settings as a flattened `BMessage` in `~/config/settings`.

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
| `.docx`, `.odt`, `.rtf`, plain text | The Translation Kit (`BTranslatorRoster`), pugixml (MIT) for the XML, a zip library (to choose: see below), Haiku's RTF and plain-text translators (MIT) as the starting point | one translator add-on per format, see "File formats" |
| Document model | | the Document Kit, see "File formats" |
| Spell check | Hunspell's documented dictionary format (`.aff` and `.dic`) | the shared spelling kit (round 5) that reads those dictionaries; in Writan the underline and the suggestions menu |
| Settings window | the frame of R5's Settings, as Aomi's settings window (`distro/apps/aomi/AomiSettings.*`): `BSidebar`, `BPageHeader`, `BCardLayout`, Revert and Defaults | the window is shared with Aomi through `libr5ui` (second user, `AGENTS.md` LibR5) |
| About Writan | Haiku's `BAboutWindow` or the About R5 header card (`BCard`, `B_CARD_DOCUMENT`), `BIconView` | |
| Print and Save as PDF | `BPrintJob`, the "Save as PDF" printer (`distro/print/pdfwriter`) | the page view draws each page into the print job |
| File dialogs, alerts | `BFilePanel`, `BAlert`, `BNotification` | |

The Document Kit is the one new shared library. If a second program needs the ruler, the segmented control or the layout engine, it moves to `libr5ui` (or a new library) with a fixed ABI, per `AGENTS.md`, LibR5.

## What was checked, and the gaps

- **SkParagraph is not available.** R5's Skia is built only for app_server, linked statically, without SkParagraph, SkShaper, SkUnicode, HarfBuzz or ICU (`docs/APP-SERVER-GPU-DRAWING.md`, Q1). A program cannot use it. Hence the owner's choice of an own layout on HarfBuzz.
- **HarfBuzz 14.2.0 (MIT), ICU 74 (Unicode licence) and gcc 13.3** are in the Haiku package repository the build uses. C++20 builds.
- **DuckX** (MIT, "Copyright (c) 2019 AMIR"): reads and writes paragraphs and runs. Its README names no styles, tables, images, headers or footers. Too thin to build on; useful as a reading example.
- **minidocx** (MIT, "Copyright (c) 2022-2025 Xie Zequn", C++20): sections, paragraphs, rich text, tables, pictures, styles and lists, but **write only**, and the README says 1.0 is in beta and not for production. Not used as a dependency; R5's DOCX translator reads and writes `.docx` itself, so reading and writing share one model, the Document Kit.
- **Save as PDF draws no underline or strikeout** (`distro/print/pdfwriter/README.R5.md`). A word processor needs both. This must be fixed in PDF Writer before Writan ships; it is part of Writan's first step, not a separate project.
- **Hunspell itself is not used.** It is under MPL-1.1, GPL-2.0-or-later or LGPL-2.1-or-later. The shared spelling kit is R5's own MIT code that reads the documented Hunspell dictionary format instead, so no Hunspell code is linked. The dictionaries are data with licences of their own (English from SCOWL, Dutch from OpenTaal; to be confirmed per language). Report the dictionaries before round 5.
- **The zip library** is not chosen yet. Candidates are zlib's own minizip (Zlib) or kuba--/zip (to be checked). Report before round 4.

## Round 1 decisions (owner, 2 Dec 2026)

Made in the question dialog before any code of round 1.

- **Shared classes in `libr5ui`.** The Theme page's segmented control moves to `libr5ui` as `BAppearanceKit::BSegmentedControl`; the Theme page and Writan use it. The settings window frame becomes `BAppearanceKit::BSettingsWindow`, and Aomi moves onto it. About Writan uses a new `BAppearanceKit::BAboutPanel` (Device Manager already had this look privately and moves onto it). Haiku's `BAboutWindow` keeps its name and is not changed.
- **Drawing shaped text.** Runs that HarfBuzz maps one character to one glyph are drawn with `DrawString()` and escapements, so they stay sharp and stay text in a PDF. Runs that HarfBuzz shapes (Arabic joining, ligatures, marks) are drawn as `BShape` outlines from HarfBuzz.
- **The Document Kit** holds the model and the edits: `BDocument`, `BSection`, `BBlock`, `BParagraph`, `BTextRun`, `BDocumentEdit` and `BEditHistory` (unlimited undo).
- **The base format** is a flattened `BMessage` tree behind a 16-byte header: type code `'R5DC'`, MIME type `application/x-vnd.R5-document`, extension `.r5doc`. The attributes are `Document:Title`, `Document:Author`, `Document:Pages`, `Document:Words`, `Document:Language` and `Document:Status`.
- **ODT moves into round 1** and is the default format for saving. No MIT library in C++ reads and writes ODT, so the translator is written from OpenDocument 1.3 on pugixml (MIT) and miniz (MIT), which DOCX reuses in round 4.
- **Autosave** saves the file itself 3 seconds after the last change (no setting; the Files page has only the check box). An untitled document gets a recovery copy in `~/config/settings/Writan`, offered after a crash. There is no other safety net: as in Word, the undo history ends when the window closes.
- **Settings page icons** are Haiku icons: General is `File_Text`, Files is `Document_Save`.
- **Toolbar glyphs.** Undo, redo, the four alignments, bulleted list, numbered list, table, image, highlight and panel are new line glyphs at the end of `r5_glyph`. Find uses `R5_GLYPH_SEARCH`.

## Round 3 decisions (owner, 3 Dec 2026)

Made in the question dialog before any code of round 3.

- **Two pull requests.** 3a: columns, sections, links, bookmarks, cross-references, the table of contents, footnotes and endnotes. 3b: text boxes and shapes, charts, templates. 3b starts after 3a is merged.
- **The table of contents is always up to date.** It keeps only its title and look; its entries are made from the heading styles each time the pages are laid out, with page numbers from that layout.
- **A chart keeps its own copy of the numbers,** edited in a small grid (round 3b).
- **Built from the plan, without a mockup.** Screenshots go in the pull request.

What 3a does in Writan: Insert > Link… (Command+K), Bookmark…, Cross-reference…, Table of contents, Footnote, Endnote, Section break and Column break; the Page tab has Columns (1 to 3). Command+click follows a link or a contents entry. A link is set in a small dialog, not in a Link tab of the side panel as first planned: one field and a Remove button did not need a tab.

What 3b does in Writan: Insert > Text box, Shape (rectangle, ellipse, line, arrow) and Chart. A shape or chart sits on a line of its own, like a picture in line with the text; a click chooses it and the side panel shows a Shape or Chart tab (size, place, line, fill, kind, title, legend, numbers on the chart, alt text). Wrapping text around a shape, or a shape in front of the text, is not part of 3b. The caret goes into a text box as into a table cell. Chart with the caret in a table makes the chart from that table's numbers (a first row of text names the series, a first column of text names the rows) and puts it after the table; otherwise the chart starts with sample numbers and opens its grid. "Edit data…" in the Chart tab opens the grid again. Writan draws charts in fixed paper colours, R5 blue first, so the screen, print and PDF match; they do not follow the theme, as the plan first said. File > New from template… (Shift+Command+N) shows Blank, Letter, CV and Report as cards, then the person's own templates; File > Save as template… saves the document as ODT in `~/config/settings/Writan/Templates`. The four built-in templates are made in code (so they are translated), not read from ODT files in the system folder as planned. RTF leaves shapes and charts out.

## Round 4 decisions (owner, 3 Dec 2026)

Made in the question dialog before any code of round 4.

- **Two pull requests:** 4a (DOCX for everything of rounds 1 and 2, the attributes, the page 1 preview) and 4b (DOCX for round 3, Word's older VML shapes, and the note about what will be lost).
- **Test files are made with Word** on the build machine, by a script that saves a set of `.docx` files and opens Writan's files to check them.
- **Writan writes the Tracker preview** (`Media:Thumbnail`, page 1) when it saves. A translator that makes the preview by itself needs the layout in a shared library; that is a later round.
- **ODT stays the default format for saving.** DOCX becomes the default once the DOCX translator is mature enough.
- **Zip:** no new library. DOCX uses miniz (MIT), already in the tree for ODT.

## Public specifications

Most of Writan is built from free, public specifications, written into R5's own MIT code. Writan reads specifications, not other programs' code: no code from LibreOffice, AbiWord, Hunspell or another GPL, LGPL or MPL project is read or copied (clean room, as for the CS35L41 driver).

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

## Rounds (owner, 2 Dec 2026; rounds 3 and 6 added 3 Dec 2026)

Six rounds, in this order. Each round is one branch and one pull request, and ends in a Writan that can be used. Each round starts only after the owner's explicit go.

1. **Base.** PDF Writer draws underline and strikeout. The Writan window as in the mockup: menu bar, toolbar, ruler, side panel (Text and Page), the document model with unlimited undo, the page view with margins, and the layout on HarfBuzz and ICU. Fonts, bold, italic, underline, colour, alignment, zoom, print and Save as PDF. The Writan settings window and About Writan. The Document Kit with the base format, and the plain-text, RTF and ODT translators (ODT is the default format for saving). The document attributes, Recent documents, node monitoring and the settings file.
2. **Structure, tables and images.** Paragraph and character styles (the Styles tab), bulleted and numbered lists, headers and footers, page numbers, find and replace. Tables and images, with the Table and Image tabs of the side panel.
3. **Layout, links and objects** (owner, 3 Dec 2026). Columns, and sections with their own page setup. Hyperlinks, bookmarks and cross-references. A table of contents built from the heading styles. Footnotes and endnotes. Text boxes and simple shapes (rectangle, ellipse, line, arrow). Charts made from a table of numbers in Writan (bar, line, pie); a chart from a Word file is shown, and editing it comes later. Templates under New (letter, CV, report). If a second program needs the charts, they move to a shared R5 library, as above.
4. **Word.** The DOCX translator, read and write (with the zip report), covering everything from rounds 1 to 3, with the attributes and the page 1 preview for Tracker. Tested with files saved by Word and LibreOffice.
5. **Language and finish.** Spell check as the shared spelling kit (English and Dutch first, with the dictionary report), hyphenation. A pass in light and dark, with and without the GPU, at font size 12; an R5Book page; What's new; Writan in the regular image only (owner, 2 Dec 2026); the minimum image stays without it, and its users can install Writan as a package from Appsolutely.
6. **Tracked changes and comments** (owner, 3 Dec 2026). In Writan, and in the DOCX and ODT translators.

Each round is built with `scripts/build-locked.sh` and checked once at the end in VirtualBox. Tests: a set of `.docx` files from Word and LibreOffice opened, saved and opened again, compared by text and structure; layout tests per script (Latin, Arabic, Hebrew, CJK) at fixed sizes.
