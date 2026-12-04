<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5OS Contributors -->
# Quill

Quill is the R5 word processor: a native Be API program, MIT, in
`distro/apps/quill`. Design: PR #4802. This file is the contract for round 1.
The developer side (the Document Kit, `libr5doc.so`) is in `docs/LIBR5.md`,
"Document Kit", and R5Book `document-kit.html`.

## Pieces

| Piece | Where | Image |
|---|---|---|
| Quill | `distro/apps/quill`, `/system/apps/Quill` | regular |
| Document Kit `libr5doc.so` | `distro/doc`, headers `<document/…>` | both (the plain text translator links it) |
| ODT translator | `distro/translators/odt` | regular |
| DOCX translator (round 4a) | `distro/translators/docx` | regular |
| Plain text and RTF translators, now on the Document Kit | `distro/translators/{stxt,rtf,r5document}` | as before |
| HarfBuzz, pugixml, miniz (static) | `distro/third_party` | inside Quill and the ODT and DOCX translators |
| Noto Sans Arabic and Hebrew | `distro/fonts/noto` | both (`haiku` package) |

`scripts/apply-quill.py` copies these into the tree and adds the Jam lines.
No string patch of Haiku C++. The layout test `QuillLayoutTest`
(`distro/apps/quill/test`) is not in the image.

## Files

- Every file goes through `BTranslatorRoster`. Quill has no reader or writer
  of its own. The base format is the Document Kit's (`R5DC`, a 16-byte
  header and a flattened `BMessage`); Quill reads it directly.
- The default format is ODT. Save as picks the format by the extension the
  person types (`.odt`, `.docx`, `.rtf`, `.txt`, `.r5doc`); no extension
  gives ODT and adds `.odt`. DOCX becomes the default once the DOCX
  translator is mature enough (owner, 3 Dec 2026).
- Save writes back in the format the file was opened in. When no translator
  writes that format, Save opens Save as.
- `.txt` keeps the text only. ODT lists and tables are read as plain
  paragraphs in round 1.
- `.rtf` and `.docx` open in Quill (Quill is the preferred program of
  `text/rtf` and of the Word document type).
  `.txt` stays with StyledEdit.

## Types and attributes

On its first start Quill installs, once (`typesVersion` 1 in the settings):
the R5 document type `application/x-vnd.R5-document` with a sniffer on `R5DC`,
`application/vnd.oasis.opendocument.text` with a sniffer, and Quill as the
preferred program of `text/rtf`. All three get the attribute list below, so
Tracker can show the columns.

Each save writes these attributes: `Title`, `Author`, `Pages`, `Words`,
`Language`, `Status` (names in `<document/DocumentDefs.h>`, `R5_DOCUMENT_ATTR_*`).

Since round 4a (`typesVersion` 2) Quill also installs
`application/vnd.openxmlformats-officedocument.wordprocessingml.document`
(`.docx`) with a sniffer and makes itself its preferred program. Each save
also writes page 1 as Tracker's preview: a 128 by 128 WebP picture in
`Media:Thumbnail`, with `Media:Thumbnail:CreationTime` one second after the
file's modification time, which is how Tracker (`Thumbnails.cpp`) knows the
picture is current. Tracker needs no change; a `.docx` from elsewhere gets
its preview the first time Quill saves it.

## Saving and recovery

- With "Save automatically" on (the default), a document with a file is saved
  3 seconds after the last change. There is no other safety copy.
- An untitled document gets a recovery copy in
  `~/config/settings/Quill/recovery` 3 seconds after the last change. It is
  removed when the document is saved or closed without saving. On the next
  start Quill offers to open or discard what is left there.
- Quill watches the open file. Moved: the window follows it. Deleted: the
  document becomes untitled and unsaved. Changed by another program: Quill
  asks "Keep mine" or "Open theirs".
- One window per document. Opening a document that is already open brings
  its window to the front.

## Window

The look follows the mockup in PR #4802. The menu bar, the toolbar, the side
panel and the status line are one glass surface (`set_view_glass()`); without
the GPU they are the theme's panel. The toolbar buttons are
`BAppearanceKit::BToolButton` (libr5ui): flat, a soft face under the mouse,
the accent tint when on; A and the highlighter show the current colour in a
bar. The menu bar is `ChromeMenuBar`, which draws only its titles on glass.
Every view on the chrome is glass too (`quill_chrome_glass()`, as in the
Wi-Fi window): app_server fills it at alpha 0, so the blur shows around
each button and label, and labels draw over it, not in a box.

The toolbar is one row 44 high at font size 12, its groups divided by a
thin line: undo and redo; style (gray until styles come), font and size;
B, I, U in a serif in their own face, A and the highlighter; alignment and
lists; table and image; then find and the side panel, which shows as on
while the panel is open. Alignment and the panel's tabs are
`BSegmentedControl`s with the accent on the chosen segment
(`SetAccentChosen()`).

The ruler is a rounded strip over the paper, lighter over the text column,
with a tick for every unit, the indents as accent triangles (the first line
from the top) and the tab stops as an L. It has no numbers.

The side panel has no boxes: bold headings, labels without a colon in a
column 62 wide. Text tab: Character (Font; Size in points with Regular,
Italic, Bold or Bold italic; Color, the five colours of the mockup; Spacing,
gray until letter spacing comes) and Paragraph (Align; Lines; Space before
and after in points; Indent left and right; List, gray until lists come).
The first-line indent is on the ruler. Underline, strikeout and highlight are
in the toolbar and the Format menu. Page tab: Page (Size, Turn), Margins (top
and bottom, left and right) and Header and footer (gray until headers come).

The status line shows page, words and language in the second text colour,
and the zoom: minus, a slider 110 wide, plus and the percentage.

## Settings

The settings are a flattened `BMessage` in
`~/config/settings/Quill/Quill_settings`. The Settings window is a
`BSettingsWindow` with two pages. General: "New documents" (page size, A4 or
Letter, and units) and "Text" (font and size for new documents). Files:
"Autosave" with "Save automatically". The headings are bold, the menus 220
wide. The page icons
are Haiku's `File_Text` and `Document_Save`, without the wrench. A change
applies at once; Revert and Defaults follow the R5 Settings rules. The first
default page size and units come from the country in the locale settings.

## Icons

- Program icon: two sheets, the blue cover with a white Q in front
  (`distro/artwork/quill-icon.svg`, GPL-3.0-or-later because it uses the
  pebble colours; design in PR #4802).
- Document icons: Haiku's PDF document icon without its flag, with a label
  that names the format in white on a colour: DOCX blue, ODT green, RTF
  purple, TXT grey. At 16 and 22 pixels only the colour shows. Round 1
  installs the TXT, RTF and ODT icons on `text/plain`, `text/rtf` and
  `application/vnd.oasis.opendocument.text` (`distro/mime_db`, copies of
  Haiku's type files); the DOCX icon is made but waits for round 3.
- Settings pages: Haiku's `File_Text` and `Document_Save`, no wrench.
- `scripts/generate-quill-icons.py` writes the program icon and the document
  icons. Change the SVG or the script, then run it; do not edit the HVIF.

## Keys

Command with N, O, S, Shift+S, P, W, Q, Z, Shift+Z, X, C, V, A, B, I, U,
Shift+L/E/R/J (alignment), ] and [ (indent), + or = and − (zoom), 0 (actual
size), Shift + and Shift − (font size), comma (Settings). Option or Control
with an arrow moves by word. Shift+Enter is a line break. A window shortcut
matches the typed character, so on keyboards where + needs Shift, Command+=
zooms in and Command+Shift+= makes the text bigger.

## Fonts

A font a document names that R5 does not have is replaced by one of the same
kind: Times New Roman, Times, Georgia, Cambria and Liberation Serif by Noto
Serif; Courier New, Courier, Consolas and Liberation Mono by Noto Sans Mono;
Arial, Helvetica, Calibri, Verdana, Segoe UI and Liberation Sans by Noto Sans
(`FontFiles::Find()`). The document keeps the name it had. Characters a font
lacks come from the Noto fonts for their script.

## Print and PDF

Print uses the Interface Kit's `BPrintJob`. Save as PDF uses the same job with
the "Save as PDF" printer (PDF Writer); the job, and so the PDF, is named after
the document without its extension. The paper size of a printed page comes
from the printer settings, not from the document. When printing, text is drawn
one character at a time with `DrawString(string, length, point)`: the printer
drivers play only that form, and drop a string with a place for each
character.

## Round 6: tracked changes and comments

- **Track changes.** Review, Track changes (Shift-Command-E) turns it on for
  the document; the choice is saved with it. While it is on, typed and pasted
  text is marked as inserted (underlined), and deleted text stays, struck
  through, until the change is accepted or rejected. A change of look
  (character, paragraph or list) is tracked too, with the look before. Each
  author has a colour of their own, and a bar in the left margin marks every
  line with a change. Deleting your own insertion removes it.
- **Review.** Accept change and Reject change act on the change at the caret,
  or on every change in the selection; Accept all and Reject all on the whole
  document. Previous change and Next change select the next one. The context
  menu has Accept change and Reject change on a changed word. Word count and
  spelling ignore deleted text.
- **Comments.** Review, New comment (Shift-Command-M) adds a comment to the
  selection (or the word at the caret); its text is typed in a card in a
  margin to the right of the page, at the height of the text it belongs to,
  with a thin line to it. Enter keeps it, Escape cancels. The text a comment
  belongs to is highlighted. A click on a card chooses it, a double click
  edits it, the secondary button gives Edit, Reply, Resolve (or Reopen) and
  Delete. A resolved comment stays in the margin in gray, and its text is no
  longer highlighted. Review, Show comments hides the margin; the margin is
  not there when a document has no comments.
- **Author.** A change or comment carries the account's full name, or its
  login name. Quill Settings, General, "Name" changes it.
- **Files.** The Document Kit keeps changes and comments (format 4).
  Word: `w:ins`, `w:del` with `w:delText`, `w:rPrChange`, `w:pPrChange`, a
  paragraph mark's `w:ins` and `w:del`, `w:trackRevisions`, `comments.xml`
  with the comment ranges, and `commentsExtended.xml` for replies and
  resolved comments. ODF: `text:tracked-changes` with insertion, deletion and
  format-change regions and their marks, `office:annotation` with its end,
  and LibreOffice's `loext:parent-name` and `loext:resolved` for replies and
  resolved comments. The "what will be lost" note no longer names tracked
  changes or comments.

## What a normal document keeps

Read from the Document Kit and the DOCX and ODT translators (4 Dec 2026).
"WordCraft" is the in-tree code of
[WordCraft](https://github.com/storytold/wordcraft) at
`2d9790c3743bd565f8708f85b448b69c93a739bd`. Its `crates/docx` and
`crates/formats` delegate the real parser to craft-libs, which is not in
the allowed trees, so that column says "delegated" unless a file in
WordCraft itself shows the behaviour. Word stays the reference.

| Feature | Document Kit | DOCX read | DOCX write | ODT read | ODT write | WordCraft | This change |
|---|---|---|---|---|---|---|---|
| Paragraphs, runs, bold, italic, underline, colour, size | yes | yes | yes | yes | yes | delegated | already |
| Styles and lists (1. a. i.) | yes | yes | yes | yes | yes | delegated | already |
| List label "1.1" (`%1.%2.`) and 01, 02 | pattern and `B_NUMBER_DECIMAL_ZERO` | yes | yes | no | no | delegated | DOCX in this change; ODT list styles left out |
| Tables, merged cells, header rows, cell shading | yes | yes | yes | yes | yes | delegated | already |
| Row height, row that may not break | `RowHeight`, `RowMayBreak` | yes | yes | no | no | delegated | DOCX in this change; ODT left out |
| Nested table drawn | kept, not drawn | kept | kept | kept | kept | delegated | left out: layout, same family as floating pictures |
| Pictures | yes | yes | yes | yes | yes | delegated | already |
| Theme fonts (major, minor) | the family name | resolved to a name | the name, not the token | n/a | n/a | delegated | already on read |
| Hidden text, small caps, all caps | flags | yes | yes | `text:display`, `fo:font-variant`, `fo:text-transform` | yes | delegated | this change |
| Character spacing, raised and lowered text | `spacing`, `position` | yes | yes | `fo:letter-spacing`, `style:text-position` | yes | delegated | this change |
| Contextual spacing | flag | `w:contextualSpacing` | yes | `style:contextual-spacing` | yes | delegated | this change |
| Paragraph border and shading | yes | `w:pBdr`, `w:shd` | yes | `fo:border*`, `fo:background-color` | yes | delegated | this change |
| Header and footer | yes | default | yes | `style:header`, `style:footer` | yes | delegated | already |
| First-page and even-page header and footer | four flows, `B_PAGE_TITLE`, `B_PAGE_EVEN` | `titlePg`, type first and even, `evenAndOddHeaders` | yes | `header-first`, `header-left` and the footers | yes | delegated | this change |
| Page number and page count | yes | yes | yes | yes | yes | delegated | already |
| Date, time, author, title, file name | five fields | yes | yes | `text:date` and the matching elements | yes | delegated | this change |
| Subject and keywords | `Subject()`, `Keywords()` | `dc:subject`, `cp:keywords` | yes | `dc:subject`, `meta:keyword` | yes | delegated | this change |
| Links, bookmarks, notes, contents | yes | yes | yes | yes | yes | delegated | already |
| Tracked changes and comments in the body | yes | yes | yes | yes, with the ODF limits below | yes | delegated | already (round 6) |
| Tracked changes on tables, images, sections | no | dropped | no | no | no | delegated | left out: the kit has no change on a block |
| Moved text kept as a move | no | `w:moveFrom` / `w:moveTo` become delete and insert | written as delete and insert | ODF has no move | no | delegated | left out: Word still round-trips the text; a move id needs a new change kind |
| Comments in headers, footers, notes, text boxes | the runs can sit there | read where the reader walks | not written there | not written there | no | delegated | left out: Word's comment part does not attach them there in the writer we have |
| Deleted paragraph break, paragraph look change (ODF) | the kit can hold them | yes | yes | ODF has no place for the look before, or for a deleted break | no | delegated | left out for ODF; Word drops ODF tracked changes |
| Shape, SmartArt, equation, chart we cannot draw | the fallback picture, when Word stored one | `mc:AlternateContent`: a choice with no text and no picture uses the fallback picture | we do not write those objects | n/a | n/a | `crates/docx/tests/it/fixtures.rs` | this change, read only |
| Charts you can edit in Word | a chart block, no workbook | the chart, not the workbook | the chart | the chart | the chart | delegated | left out (#4835): not a small addition |
| Page numbers in a saved table of contents | the contents block | the field, not a frozen number | the field | the field | the field | delegated | left out (#4834): not a small addition |
| Text beside a floating picture | wrap flags, layout does not flow around | read | written | read | written | delegated | left out (#4831), as asked |
| Where a shape sits on the page | inline, on its own line | read as inline | written inline | read as inline | written inline | delegated | left out (#4836), as asked |
| Flat ODT (`.fodt`) | the same document | n/a | n/a | no | no | `export_flat` is a wrapper | left out: the reader would have to accept office XML that is not a ZIP |
| `text:section`, figure and table numbers (`text:sequence`) | no section object, no sequence field | n/a | n/a | walked or skipped with the lost note | no | delegated | left out |
| ODT package Word can open | n/a | n/a | deflate, version 20, sizes in the local header | n/a | stored `mimetype` first, version 20, sizes in the local header, ASCII names | `crates/validate/tests/common/raw_zip.rs` | this change. Word opened synthetic packages; a file Quill itself saved is not opened yet |
| Comment cards inside the default window | n/a | n/a | n/a | n/a | n/a | n/a (UI is Quill's) | this change, not booted |

## Limits in round 6

- Changes to tables, images and sections are not tracked; text and look in
  table cells is.
- Next and Previous change look in the body, not in table cells.
- ODF does not keep a deleted paragraph break or a change of a paragraph's
  look, and a format change keeps no look before (ODF has no place for it).
- Comments in a header, footer, note or text box are not written to Word.
- The first character typed with tracking on is an undo step of its own.
- Word's moved text (`w:moveFrom`, `w:moveTo`) comes in as a deletion and an
  insertion.
- The ODF changes and LibreOffice's replies and resolved comments were not
  opened in LibreOffice. Word drops ODF changes when it opens a file, and it
  does not open the ODT files Quill writes (a ZIP detail from round 1,
  #4864).
- With comments shown, the page and the comment margin are one unit. When
  they fit in the view they stay at the chosen zoom and are centred
  together. When they do not, Quill lowers the zoom until every card is
  inside the view, including the default window with the side panel open.
  Hiding the comments puts the chosen zoom back. Without comments the page
  is unchanged.

## Round 5: spelling and hyphenation

- Spelling as you type, with the Spelling Kit (`libr5spell.so`,
  `docs/LIBR5.md`, "Spelling Kit"): a wavy red line under a misspelt word in
  the body and in table cells. The word being typed is checked when the
  caret leaves it. Tools, "Check spelling as you type" turns it off; the
  choice is kept in Quill's settings.
- A right click on a misspelt word: the suggestions in bold, Add to
  dictionary, Ignore, Language, then Cut, Copy and Paste. Add to dictionary
  writes the personal dictionary that every program shares; Ignore lasts
  until the window is closed.
- Tools, "Next misspelling" (Command-;) selects the next misspelt word after
  the caret, and wraps round to the start once.
- Language: every paragraph is checked in its language. Tools, Language and
  the context menu set it: with a selection, for the selected text; without
  one, for the whole document. "Do not check" (`zxx`) leaves text unchecked.
  The language at the caret is in the status bar; a click there opens the
  same list. Word and ODF documents keep the language (`w:lang`,
  `fo:language` and `fo:country`).
- Hyphenation: Tools, Hyphenation turns it on for the document. A paragraph
  can be left out with "Hyphenate this paragraph" in the Text tab's
  Paragraph box. A word of five letters or more may be broken at the end of a
  line; the hyphen is drawn, but it is not in the text. Word: `w:autoHyphenation`
  in the settings and `w:suppressAutoHyphens` on a paragraph. ODF:
  `fo:hyphenate` (true in the default style, false on a paragraph left out).
- Dictionaries: English (US and UK), Dutch and French (all variants), with
  hyphenation patterns for each. Their licences are in About R5 and in
  `distro/spelling/data/README.md`.

## Limits in round 5

- No German yet (owner, 3 Dec 2026); other languages need a dictionary in
  `~/config/non-packaged/data/spelling`.
- Text in headers, footers, notes, text boxes and shapes is not checked.
- No grammar check, no autocorrect, no thesaurus.
- Hyphenation is not done in right-to-left text. A line takes the last
  hyphenation point that fits; lines are not balanced.
- Word's hyphenation zone, the limit on hyphens in a row and manual
  (optional) hyphens are not read or written.
- StyledEdit and Mail do not use the kit yet (#4803).

## Round 4b: the rest of Word

The DOCX translator now also reads and writes what round 3 added:

- Links (`w:hyperlink` to a web address or a bookmark, and the HYPERLINK
  field). Written as `w:hyperlink`, a web address as an external
  relationship.
- Bookmarks (`w:bookmarkStart`; Word's own `_GoBack` and `_Toc` marks are
  left out). Written with a name Word accepts: letters, digits and `_`, at
  most 40, starting with a letter.
- Cross-references: REF (the text, or with `\p` above or below) and
  PAGEREF. Written as those fields; Word shows the paragraph's text, and "?"
  for a page or a direction until its fields are updated.
- Footnotes and endnotes from `footnotes.xml` and `endnotes.xml`, with their
  pictures; written with Word's separator lines and a space after the number.
- Tables of contents: Word's TOC field, in its `w:sdt` or on its own; the
  levels (`\o`), links (`\h`), page numbers (`\n` turns them off), dot
  leaders from the entries' tab, the title from a TOC Heading paragraph.
  Quill makes the entries itself. Written as a TOC field in a `w:sdt` with
  the headings as entries, without page numbers; Word adds those when the
  table is updated.
- Text boxes, rectangles, ellipses, lines and arrows (Word 2010 shapes,
  `wps:wsp`), with fill and line from the shape or its theme style. Written
  inline as `wps:wsp`.
- Charts: bar (columns), line (also area) and pie (also doughnut) charts
  from the numbers Word caches in the chart part, with title, legend and
  values. Written as a chart part with its numbers cached and no workbook,
  so Word shows the chart but cannot edit its data.
- Word's older VML drawings (`w:pict`): pictures, rectangles, ovals, lines
  and text boxes; the picture of an embedded object (`w:object`).

What will be lost: the reader lists what it could not keep as strings in
the `r5:lost` field of the translator's extension message ("tracked
changes", "comments", "fields", "equations", "SmartArt", "shapes",
"drawings", "charts", "objects", "page headers"). Quill passes that message
to `Translate()` and shows a `BNote` above the page that names them; it goes
away after the first save.

## Limits in round 4b

- A shape Quill cannot draw (a star, an arrow block, a callout), a group of
  shapes, a drawing canvas, SmartArt and equations are left out, and named
  in the note. Shapes are read and written inline; their place on the page
  is not kept.
- A chart with more than 12 series keeps the first 12; scatter and other
  chart types are left out.
- Bookmark names change to Word's rules when written.
- Word's TOC in its own styles (TOC 1 to 3) is not read; Quill's entries
  take its look.
- A saved table of contents has no page numbers, and a cross-reference to a
  page shows "?", until Word or LibreOffice updates the fields (Word does so
  when it prints or exports a PDF) (#4834).
- A bookmark is a place in Quill. Written to Word it runs to the end of its
  paragraph, so that a cross-reference to its text shows that paragraph.
- A chart saved as DOCX keeps its numbers in the chart part only, without a
  workbook: Word shows it, but cannot edit its data (#4835).
- First-page and even-page headers and footers are left out and named in the
  note (#4832).

## Round 4a: Word documents

The DOCX translator (`distro/translators/docx`, `DOCXTranslator`, signature
`application/x-vnd.R5-DOCXTranslator`) reads and writes Word documents
(ECMA-376 Part 1, transitional, as Word saves them) to and from the base
format, on pugixml and miniz like the ODT translator. It covers rounds 1 and
2 and part of 3a:

- Text: runs with font, bold, italic, underline, strikeout, size, colour,
  highlight (Word's named colours, any other as shading), language; tabs,
  line breaks, page and column breaks.
- Paragraphs: alignment, spacing, line spacing, indents, tab stops, keep
  with next, page break before.
- Styles: `w:docDefaults` and Normal are the document's defaults; the other
  paragraph and character styles become document styles, matched to the
  standard ones by name in any case ("heading 1" is Heading 1). Written
  back under Word's IDs and names, Heading N with its outline level.
- Lists from `numbering.xml` (bullets, the five number styles, start,
  indents), written back one `w:num` per list.
- PAGE and NUMPAGES fields (`w:fldSimple` and `w:fldChar`); any other field
  shows the result Word stored.
- Tables: column widths, merged cells both ways (`w:gridSpan`, `w:vMerge`),
  header rows, shading, borders from the table or its style, vertical
  alignment, cell padding. In a cell, as in Word, the spacing of the
  document defaults does not count: the table style's, or none (no space
  after, single lines), unless Normal sets its own.
- Pictures: inline and anchored (`wp:inline`, `wp:anchor`), size, wrap,
  alternative text, a Caption paragraph after a picture as its caption.
  A floating picture comes before the paragraph it is anchored in, so that
  paragraph runs beside it, and is written back inside that paragraph.
  A picture Word cannot read (WebP, SVG) is written as PNG.
- Sections (also in round 4a, cheap with the rest): every `w:sectPr` with
  page size, orientation, margins, first page number, columns, and the
  default header and footer; a section without its own takes the one before,
  as in Word.
- Title, author and language from and to `docProps/core.xml`.

Word test files: `scripts/quill-docx-samples.ps1` drives Word on Windows to
write a set of `.docx` files and their PDFs into `generated/quill-docx`;
with `-Check` it opens the files Quill wrote in Word.

## Limits in round 4a

- Links, bookmarks, cross-references, footnotes and endnotes, tables of
  contents, text boxes, shapes, charts and Word's older VML pictures are
  round 4b. A link is read and written as its text; a bookmark, reference
  or note field is left out when written.
- Only the default header and footer; the first-page and even-page ones are
  not read.
- Tracked changes: deleted text is left out, inserted text kept; comments
  are left out. The "what will be lost" bar is round 4b.
- Hidden text (`w:vanish`) is left out.
- Word's contextual spacing (no space between list items in List
  Paragraph) is not read: list items keep the space after a paragraph.
- Text does not run beside a floating picture (the round 2b limit); the
  picture stands on its own lines at the right or left.
- A number format beyond the five (ordinal, Chinese and others) reads as
  1, 2, 3; a label with more than one number ("1.1") keeps only the last.

## Round 2b: tables and images

- **Tables.** Insert > Table… (or the table button) asks for rows, columns
  and a header row, 3 by 3 to start, and puts the table at the caret, as wide
  as the text column; the caret goes into the first cell. Text in a cell is
  typed and formatted like any paragraph. Tab goes to the next cell and
  Shift-Tab back; Tab in the last cell adds a row. Dragging from one cell to
  another chooses cells. The Table menu and the Table tab of the side panel
  insert rows above and below and columns left and right, delete a row, a
  column or the table, merge the chosen cells and split a merged one. The
  Table tab sets the size, header row, banded rows, the borders (none,
  between rows, all), the shading of the chosen cells and their alignment
  (left, center, right; top, middle, bottom). A row is never split over two
  pages; rows a merged cell spans stay together. A table wider than the text
  column is drawn narrower.
- **Images.** Insert > Image… (or the image button) opens a file panel; any
  picture a translator reads goes in at 96 pixels to the inch, no wider than
  the text column. The file's bytes are kept as they are. A click chooses the
  image (a frame with corners); Delete removes it, and Backspace at the start
  of the paragraph after it chooses it first. The Image tab sets the size
  (keep proportions), the wrap, a caption and an alt text, and has Replace…
  and Reset size.
- **The fourth tab** of the side panel follows the selection: Table while the
  caret is in a table, Image while an image is chosen, off otherwise.
- **Find** looks in table cells too; Replace all works there.
- **Files.** ODT writes and reads tables (column widths, header rows, merged
  cells, shading, borders, vertical alignment) and images (stored in
  `Pictures/`, with the wrap, the alt text and the caption paragraph). RTF
  writes and reads tables (`\trowd`, `\cellx`) and PNG and JPEG pictures
  (`\pict`). Plain text gives a table's
  cells with tabs between them.

## Limits in round 2b

- Text does not flow beside a square-wrapped image: the image stands on its
  own lines, at the left or right. The wrap is kept in the document and in
  ODT.
- An image cannot be dragged to another place or resized with the mouse; the
  Image tab sets the size. "Fixed on page" is not there yet.
- Header rows are not repeated on the next page.
- A table or image in a table cell, or in a header or footer, is kept but
  not shown.
- Shift with the arrows or a click does not extend a selection from the
  body into a table or out of it; a selection over a whole table (from the
  paragraph before to the one after) works and deletes the table with it.
- RTF keeps only PNG and JPEG pictures and does not keep merged cells;
  banded rows come back as cells with their own shading.

## Round 2a: styles, lists, header and footer, find

- **Styles.** A new document has the standard styles of the Document Kit
  (Body text, Title, Heading 1, Heading 2, Quote, Caption, Strong, Emphasis).
  The style menu in the toolbar and the Styles tab of the side panel set the
  paragraph style; the Styles tab also sets a character style. Each style is
  shown in its own look. "New style…" makes a paragraph style from the text
  at the caret ("Style 2", "Style 3", …) and applies it; "Match selection"
  changes the chosen style to the look at the caret, and every paragraph with
  that style follows. Return after a heading gives the style's next style.
- **Lists.** Bullets and numbers from the toolbar, the Format menu
  (Command-Option-L, Command-Option-N) and the List menu of the Text tab.
  A new list item next to a list of the same kind joins that list. Tab at the
  start of an item, or Indent more, goes one level down; Shift-Tab or Indent
  less one level up; Return in an empty item ends the list.
- **Header and footer.** The Page tab turns them on per section; the caret
  then goes into them. A click in the top or bottom margin of a page edits
  them. "Numbers" puts the page number in the footer, centred: "1",
  "Page 1" or "Page 1 of 3", as fields that show each page's own number.
  "Start at" sets the first number.
- **Find and replace.** Command-F opens the find bar under the toolbar:
  every hit is marked, the current one darker, with "3 of 12"; Command-G and
  Shift-Command-G go to the next and previous one. Match case, whole words,
  Replace and Replace all (one undo step).
- **Files.** ODT writes and reads the named styles, lists with their list
  styles, and the header and footer with page number fields. Plain and styled
  text write a list item with its label ("• ", "1. ") and leave fields out;
  RTF writes the label and a tab.

## Limits in round 2a

- Tables and images come in round 2b; ODT tables still come in as
  paragraphs.
- "New style…" has no name dialog; a style is named "Style 2" and so on.
- The header and footer are the same on every page of a section (no first
  page or left and right pages), and only the first section's are written to
  ODT.
- A page break before a paragraph is kept in the document and in ODT, but the
  pages do not break there yet.
- Find looks in the body text, not in the header and footer.
- Replace all is one undo step per section.
- RTF does not write page number fields.
- RTF does not keep styles or the header and footer; a list item is written
  as its label and a tab, so it comes back as plain text.

## Limits in round 1

- No input methods.
- Styles, tables, images, lists and find are shown gray (styles, lists and
  find since round 2a).
- ODT lists and tables come in as plain paragraphs (lists since round 2a).
- A page break from another program (`fo:break-before="page"` in ODT) is not
  kept (since round 2a it is kept, but not laid out yet).
- The menu bar, toolbar, side panel and status line are glass; the ruler is
  not, because it changes with every scroll and zoom.
- The colour dots have no "own colour" dot yet (the mockup's rainbow).
- Print on a real printer was not tried.
