<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5OS Contributors -->
# Writan

Writan is the R5 word processor: a native Be API program, MIT, in
`distro/apps/writan`. Design: PR #4802. This file is the contract for round 1.
The developer side (the Document Kit, `libr5doc.so`) is in `docs/LIBR5.md`,
"Document Kit", and R5Book `document-kit.html`.

## Pieces

| Piece | Where | Image |
|---|---|---|
| Writan | `distro/apps/writan`, `/system/apps/Writan` | regular |
| Document Kit `libr5doc.so` | `distro/doc`, headers `<document/…>` | both (the plain text translator links it) |
| ODT translator | `distro/translators/odt` | regular |
| DOCX translator (round 4a) | `distro/translators/docx` | regular |
| Plain text and RTF translators, now on the Document Kit | `distro/translators/{stxt,rtf,r5document}` | as before |
| HarfBuzz, pugixml, miniz (static) | `distro/third_party` | inside Writan and the ODT and DOCX translators |
| Noto Sans Arabic and Hebrew | `distro/fonts/noto` | both (`haiku` package) |

`scripts/apply-writan.py` copies these into the tree and adds the Jam lines.
No string patch of Haiku C++. The layout test `WritanLayoutTest`
(`distro/apps/writan/test`) is not in the image.

## Files

- Every file goes through `BTranslatorRoster`. Writan has no reader or writer
  of its own. The base format is the Document Kit's (`R5DC`, a 16-byte
  header and a flattened `BMessage`); Writan reads it directly.
- The default format is ODT. Save as has a Format menu on the save panel
  (`SavePanel.cpp`, the shape of Haiku's Icon-O-Matic save panel): it lists
  the formats a translator writes, plus the R5 document, and starts at the
  file's own format, else at the format chosen last (`save format` in the
  settings). Choosing one puts its extension on the name; on Save the menu
  picks the writer and replaces a known extension the person typed. Without
  the menu (a panel Writan does not know) the extension picks the format
  (`.odt`, `.docx`, `.rtf`, `.txt`, `.r5doc`); no extension gives ODT and
  adds `.odt`. DOCX becomes the default once the DOCX
  translator is mature enough (owner, 3 Dec 2026).
- Save writes back in the format the file was opened in. When no translator
  writes that format, Save opens Save as.
- `.txt` keeps the text only. ODT lists and tables are read as plain
  paragraphs in round 1.
- `.rtf` and `.docx` open in Writan (Writan is the preferred program of
  `text/rtf` and of the Word document type).
  `.txt` stays with StyledEdit.

## Types and attributes

On its first start Writan installs, once (`typesVersion` 1 in the settings):
the R5 document type `application/x-vnd.R5-document` with a sniffer on `R5DC`,
`application/vnd.oasis.opendocument.text` with a sniffer, and Writan as the
preferred program of `text/rtf`. All three get the attribute list below, so
Tracker can show the columns.

Each save writes these attributes: `Title`, `Author`, `Pages`, `Words`,
`Language`, `Status` (names in `<document/DocumentDefs.h>`, `R5_DOCUMENT_ATTR_*`).

Since round 4a (`typesVersion` 2) Writan also installs
`application/vnd.openxmlformats-officedocument.wordprocessingml.document`
(`.docx`) with a sniffer and makes itself its preferred program. Each save
also writes page 1 as Tracker's preview: a 128 by 128 WebP picture in
`Media:Thumbnail`, with `Media:Thumbnail:CreationTime` one second after the
file's modification time, which is how Tracker (`Thumbnails.cpp`) knows the
picture is current. Tracker needs no change; a `.docx` from elsewhere gets
its preview the first time Writan saves it.

## Saving and recovery

- With "Save automatically" on (the default), a document with a file is saved
  3 seconds after the last change, over the file only when nothing is lost:
  an R5 document, or an ODT or DOCX file whose "can't keep" note is empty.
  Otherwise the change goes to a recovery copy, and closing asks whether to
  save (code review of 4 Dec 2026, A2).
- Every save goes through `r5_replace_file()`: the new file is written next
  to the old one and replaces it in one step, with the old file's own
  attributes and permissions. A crash or a full disk leaves the old file.
- Save as asks before replacing a file when Writan added the extension to
  the typed name.
- An untitled document gets a recovery copy in
  `~/config/settings/Writan/recovery` 3 seconds after the last change. It is
  removed when the document is saved or closed without saving. On the next
  start Writan offers to open or discard what is left there.
- Writan watches the open file. Moved: the window follows it. Deleted: the
  document becomes untitled and unsaved. Changed by another program: Writan
  asks "Keep mine" or "Reload".
- One window per document. Opening a document that is already open brings
  its window to the front.

## Window

The look follows the mockup in PR #4802. The menu bar, the toolbar, the side
panel and the status line are one glass surface (`set_view_glass()`); without
the GPU they are the theme's panel. The toolbar buttons are
`BAppearanceKit::BToolButton` (libr5ui): flat, a soft face under the mouse,
the accent tint when on; A and the highlighter show the current colour in a
bar. The menu bar is `ChromeMenuBar`, which draws only its titles on glass.
Every view on the chrome is glass too (`writan_chrome_glass()`, as in the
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
`~/config/settings/Writan/Writan_settings`. The Settings window is a
`BSettingsWindow` with three pages. General: "New documents" (page size, A4 or
Letter, and units) and "Text" (font and size for new documents). Files:
"Autosave" with "Save automatically". AutoCorrect (round 7): "Replace text as
you type", the replacement list, and smart quotes. The headings are bold, the menus 220
wide. The page icons
are Haiku's `File_Text` and `Document_Save`, without the wrench. A change
applies at once; Revert and Defaults follow the R5 Settings rules. The first
default page size and units come from the country in the locale settings.

## Icons

- Program icon (20 Dec 2026): a writing pad with a fountain pen, drawn the
  Haiku way: the floor axes, the black outline and a shadow on the floor to
  the right (`distro/artwork/writan-icon.hvif`, MIT; design in
  `docs/design/WRITAN.md` and `docs/design/ICON-PERSPECTIVE.md`,
  pull request #5710). It
  replaced the tile of 4 Dec 2026.
- Document icons: Haiku's PDF document icon without its flag, with a label
  that names the format in white on a colour: DOCX blue, ODT green, RTF
  purple, TXT grey. At 16 and 22 pixels only the colour shows. Round 1
  installs the TXT, RTF and ODT icons on `text/plain`, `text/rtf` and
  `application/vnd.oasis.opendocument.text` (`distro/mime_db`, copies of
  Haiku's type files); the DOCX icon is made but waits for round 3.
- Settings pages: Haiku's `File_Text` and `Document_Save`, no wrench.
- `scripts/generate-writan-icon.py` writes the program icon into
  `Writan.rdef` and `distro/artwork/writan-icon.hvif` (`--check` compares);
  `scripts/generate-writan-icons.py` writes the document icons. Change a
  script, then run it; do not edit the HVIF.
- `distro/artwork/writan-icon.svg` and `writan-icon-flat.svg` are the
  tile of 4 Dec 2026, kept as a record of that design: nothing in the
  product or the mockups reads them, and they are not the program icon.
  `scripts/build_writan_svg.py` writes them; its geometry is still the
  base of Sendan's earlier tile (`scripts/build_sendan_svg.py`), which the
  mail mockups show.

## Keys

Command with N, O, S, Shift+S, P, W, Q, Z, Shift+Z, X, C, V, A, B, I, U,
L/E/R/J (alignment, as in Word), Shift+E (Track changes), Shift+R (ruler),
] and [ (indent), + or = and − (zoom), 0 (actual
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
the document without its extension. A PDF gets the paper size of the document,
page by page, so a landscape section stays landscape (owner, 24 Dec 2026). The
print window then says "As in the document" next to Paper setup: Writan sends
the name of the PDF printer as `r5:document_paper` in the job settings. On
paper the size comes from the printer settings, also when another printer is
chosen in that window. When printing, text is drawn
one character at a time with `DrawString(string, length, point)`: the printer
drivers play only that form, and drop a string with a place for each
character. The watermark is drawn first, behind the text. Its color is mixed
with the white of the paper and not drawn see-through, because a PDF 1.3 (PDF
Writer's default) has no transparency.

## Round 8: equations, reasons for failed edits, review #4933

- **Equations.** Insert, Equation (Option-Command-=) puts an empty equation
  at the caret, with the prompt "Type equation here." The caret goes into
  the structure: arrows move through it, Home and End go to the ends of a
  row, Tab goes to the next empty place, Up and Down between rows, Escape
  leaves. Typing a linear form builds it up on Space, Tab or a relation, as
  Word does (`a/b` becomes a fraction), and Math AutoCorrect turns `\alpha`
  into α. Enter builds up what is left. The context menu has the actions of
  the structure at the caret (add a row, remove the brackets, …). Paste in
  an equation puts the plain text in it. Typing, deleting and moving are
  undone in steps as in the text.
- **The Equation tab.** Built-In (ready-made equations), the structure
  galleries (Fraction, Script, Radical, Integral, Large Operator, Bracket,
  Function, Accent, Limit and Log, Operator, Matrix; WordCraft's), Form
  (Professional, Linear), Normal text and Symbol…. A ready-made equation
  chosen in an empty one fills it.
- **Drawing.** The layout follows the OpenType MATH table through HarfBuzz
  (WordCraft's math layout, ported): Cambria Math when it is installed,
  else the nearest open math font, Noto Sans Math (OFL-1.1) in the image.
  An equation is drawn inline at the size, colour and font of its run, and
  printed and saved as PDF with the page.
- **Files.** Document format version 7 (`BEquation`, `docs/LIBR5.md`).
  DOCX reads and writes `m:oMath` and a one-line `m:oMathPara`; ODT a
  formula object with its MathML. An equation the kit cannot read, or a
  display equation of more than one line, is kept as before and shown as
  its text. A matrix or nesting past the limits is cut, and the "can't
  keep" note says "equation rows, columns or nesting over the limit".
- **A reason for every failed edit (B31).** A `BDocumentEdit` factory
  returns an edit whose `InitCheck()` says why it failed; Writan shows that
  reason ("Couldn't make this change: …"), except `B_BAD_VALUE`, a key that
  does nothing at that place.
- **Review #4933 and its check.** The 104 findings of review #4933
  (`docs/reviews/WRITAN-2026-12.md`) are fixed in six commits, one per
  area (lost work, hostile files, crashes and threads, wrong results, speed,
  API and rules),
  with tests (`distro/apps/writan/test/hostile`, guest steps). Gemini's
  check of that work (#4940, `docs/reviews/WRITAN-ROUND8-CHECK-2026-12.md`)
  found 47 more (N1 to N47) and four partial fixes (2.17, 2.18, 3.11, 4.5);
  all are fixed in five more commits, each answering its ids. N33 is not a
  bug: `BTextEncoding` is in `libbe` (`locale_kit.o`). `CHANGELOG.md` has
  the list.
- **Translators without app_server.** The StyledEdit, RTF and ODT
  translators read and write styled text through
  `GetFlattenedStyledText()` and `SetToFlattenedStyledText()`, so they no
  longer start a `BApplication`. The StyledEdit translator decodes other
  encodings with ICU in one pass, so a character cut by a read stays whole.

## Limits in round 8

- Only DOCX and ODT read and write equations. Plain text and styled text
  get U+FFFC in place of an equation.
- A display equation of more than one line stays kept and is shown as its
  text; it cannot be edited.
- Paste into an equation takes plain text only, at most 20000 characters,
  and does not build it up.
- An equation in a right-to-left paragraph runs left to right; its
  structure is not mirrored.
- Part g, the Word 97-2003 `.doc` translator, is not in this round.
- A matrix cut to 1000 rows is one line far taller than a page; Writan
  shows the note, but only the top of the matrix is on the page.
- Built and run in QEMU on 7 Dec 2026 (`CHANGELOG.md`): Insert, Equation
  and Option-Command-= start an equation with its hint, and typing builds
  up a/b, x^2 and \alpha. Not tested in that run: the Equation tab's
  structures and formulas, editing an equation opened from a file, ODT
  equations made by LibreOffice, and printing an equation.

## Round 7: contents page numbers, case, symbols, AutoCorrect, columns, floating pictures

- **Saved tables of contents.** A table of contents saved to Word or
  OpenDocument carries the page number of each heading after a right tab
  with a dotted leader, and a page reference (`PAGEREF`, `text:bookmark-ref`)
  carries its page. Writan's layout hands the numbers to the translator in
  the `ioExtension` message (`R5_DOCUMENT_PAGES_HEADING_*`,
  `R5_DOCUMENT_PAGES_BOOKMARK*`, `docs/LIBR5.md`); nothing new is stored.
  The dotted leader on the page stops before the number (#4837).
- **Format, Change case.** Sentence case., lowercase, UPPERCASE, Capitalize
  Each Word and tOGGLE cASE, on the selection or the word at the caret, in
  the paragraph's language (ICU). One undo step.
- **Insert, Symbol….** A window with the recently used symbols first (16,
  kept in Writan's settings), a search field, Haiku CharacterMap's block
  list and grid (copied, `CharacterView`, `UnicodeBlockView`,
  `UnicodeBlocks`), the name and code of the chosen character, Close and
  Insert. A double click inserts.
- **AutoCorrect.** Tools, AutoCorrect options… opens the third page of
  Writan Settings: "Replace text as you type", the list (Replace, With) with
  Add and Delete, and AutoFormat as you type, `"Straight quotes" with
  “smart quotes”`. The rules and the built-in list are WordCraft's
  (`AutoCorrect.cpp`); the quotes of each language come from ICU (CLDR):
  „…“ in German, «…» in French, “…” in English and Dutch. A correction is
  one undo step of its own: Undo puts the typed word back.
- **Layout menu.** As in Word: Columns (One, Two, Three, More columns…),
  Section break, Column break and Page…, which left Insert and Format. The
  Page tab of the side panel has Spacing under Columns.
- **Floating pictures.** The Image tab has Word's six wraps (In line with
  text, Square, Tight, Top and bottom, Behind text, In front of text), Wrap
  text (Both sides, Left only, Right only, Largest only), Position (Move with
  text, Fix position on page), and Horizontal and Vertical: what the place is
  relative to (Column, Margin, Page across; Paragraph, Margin, Page down)
  and the distance. A floating picture is dragged to a new place. Text runs
  beside it with Word's 9 points on each side; Tight follows the picture's
  opaque pixels (craft-libs `alpha_outline`). Behind text is drawn under the
  text and a click on the text over it goes to the text; In front of text is
  drawn over it. Document format version 6 (`image_format`).
- **German hyphenation.** hyph-de-1996 (hyph-utf8, MIT) in the Spelling Kit
  for every German language code. No German dictionary: igerman98 is GPL
  only since 20161207.

## Limits in round 7

- A line runs on one side of a floating picture, the side with more room;
  Both sides and Largest only are the same. Word runs text on both sides of
  a picture in the middle of a column.
- A floating picture moves the text after its place in the document only:
  text before it on the same page does not run around it. Tables do not run
  around pictures.
- A paragraph is laid out around the pictures from where it starts; when its
  lines go on to the next column or page, they keep the width they had.
- A picture dragged stays on its page; it is not moved to another page.
- Down, only an offset is read: a picture centred or at the bottom by an
  alignment comes in at the top, and the "what will be lost" note says so.
- Tight follows the opaque pixels of a PNG or another picture with alpha. A
  JPEG has no alpha and wraps as Square. Word's own wrap polygon is not
  read; the polygon written is the picture's rectangle.
- Floating shapes, text boxes and charts keep their old behaviour (#4836).
- Undo after an AutoCorrect correction puts the word back and selects it.
- French guillemets get no no-break space inside them.
- The Symbol window uses the document's font as it was when it opened.
- The AutoCorrect page icon is Haiku's `File_Text`.
- Parts f (equations) and g (`.doc`) are not in this round: both are ports
  of several thousand lines, moved to round 8 by the owner (4 Dec 2026).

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
  login name. Writan Settings, General, "Name" changes it.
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
The craft-libs column names the file of
[craft-libs](https://github.com/storytold/craft-libs) at
`5299d8d97dc04648dff735d1bd6f60bd18f10b35` (the commit
[WordCraft](https://github.com/storytold/wordcraft) pins; WordCraft's own
`crates/docx` only wraps it) that does the same, and what it does. Paths
are under `crates/`. Word stays the reference. "Done" was in `main`
before this pull request; "this PR" is new here.

| Feature | Document Kit | DOCX read | DOCX write | ODT read | ODT write | craft-libs | Status |
|---|---|---|---|---|---|---|---|
| Kept as read: package parts Writan does not read | `AddKeptPart()` (format v5) | every part the package or document relates to that Writan does not read, with what it reaches; settings, core and app properties merged | written back under their own names, relationships and content types again; Writan's own parts take free names | every entry but the text, styles, meta, pictures, objects and thumbnail | written back with their manifest lines | `docx/src/read/embed.rs` and `write/embed.rs` (keep the unmodelled parts and their tree), `write/settings_merge.rs` (settings merged), `wordmodel/src/kept.rs`, `odf/src/text/kept.rs` | this PR |
| Kept as read: markup in the text | `AddKept()`, `SetKeptMarkup()`, fields 13 to 15 | fields Writan does not read, equations, content controls, form fields | as read, relationships made again | equations, fields Writan does not read, text inputs | as read, with the automatic styles they name | `wordmodel/src/kept.rs` (kept paragraphs and runs), `odf/src/text/kept.rs` (their styles) | this PR. From one format to the other the shown text is written |
| Paragraphs, runs, bold, italic, underline, colour, size | yes | yes | yes | yes | yes | `docx/src/read/props.rs`, `write/props.rs`, `odf/src/text/styles.rs`, `writer/props.rs`: run and paragraph properties | done |
| Styles and lists (1. a. i.) | yes | yes | yes | yes | yes | `docx/src/read/styles.rs`, `write/styles.rs`, `wordmodel/src/numbering.rs`: styles and numbering | done |
| List label "1.1" (`%1.%2.`) and 01, 02 | pattern and `B_NUMBER_DECIMAL_ZERO` | yes | yes | `text:display-levels`, `style:num-prefix`, "01, 02, 03, ..." | yes | `wordmodel/src/numbering.rs` (level text), `odf/src/text/styles.rs` (display levels) | DOCX done; ODT this PR |
| Tables, merged cells, header rows, cell shading | yes | yes | yes | yes | yes | `wordmodel/src/table.rs`, `odf/src/text/body/tables.rs`, `writer/tables.rs` | done |
| Row height, row that may not break | `RowHeight`, `RowMayBreak` | yes | yes | `style:row-height`, `style:min-row-height`, `fo:keep-together` | `style:min-row-height`, `fo:keep-together` | `wordmodel/src/props/table_props.rs`, `odf/src/text/writer/tables.rs` | DOCX done; ODT this PR |
| Nested table drawn | kept, not drawn | kept | kept | kept | kept | `wordmodel/src/table.rs` (a cell holds blocks) | left out: layout, the same later round as floating pictures |
| Pictures | yes | yes | yes | yes | yes | `docx/src/read/story/drawing.rs`, `write/story/drawing.rs`, `odf/src/text/frames.rs` | done |
| Theme fonts (major, minor) | the family name | resolved to a name | the name, not the token | n/a | n/a | `docx/src/fonts.rs`, `write/font_table.rs` | done on read |
| Hidden text, small caps, all caps | flags | yes | yes | `text:display`, `fo:font-variant`, `fo:text-transform` | yes | `wordmodel/src/props/char_props.rs` | done |
| Character spacing, raised and lowered text | `spacing`, `position` | yes | yes | `fo:letter-spacing`, `style:text-position` | yes | `wordmodel/src/props/char_props.rs` | done |
| Contextual spacing | flag | `w:contextualSpacing` | yes | `style:contextual-spacing` | yes | `wordmodel/src/props/para_props.rs` | done |
| Paragraph border and shading | yes | `w:pBdr`, `w:shd` | yes | `fo:border*`, `fo:background-color` | yes | `wordmodel/src/props/para_props.rs` | done |
| Header and footer, first and even pages | four flows, `B_PAGE_TITLE`, `B_PAGE_EVEN` | `titlePg`, type first and even, `evenAndOddHeaders` | yes | `header-first`, `header-left` and the footers; a first-page master page whose `style:next-style-name` is the section's | `header-left` and its footer; the first page as its own master page, because Word refuses a file with `style:header-first` | `wordmodel/src/section.rs`, `odf/src/text/page_parts.rs`, `odf/src/text/import.rs` (`first_pages`); craft-libs writes `header-first`, Word wins | done |
| Page number, page count, date, time, author, title, file name | seven fields | yes | yes | `text:page-number` and the matching elements | yes | `docx/src/read/story/fields.rs`, `write/story/field.rs`, `odf/src/text/fields.rs` | done |
| Other fields (REF to a mark, SEQ, DOCPROPERTY, ...) | kept markup, `B_KEPT_FIELD` | `w:fldSimple` and `w:fldChar` begin to end in one paragraph | as read | the other ODF field elements (sequence, variables, chapter, document statistics, ...) | as read | `docx/src/read/story/fields.rs`, `wordmodel/src/fields.rs` (parse and update them) | this PR, kept and shown with their last result; Writan does not update them |
| Subject and keywords | `Subject()`, `Keywords()` | `dc:subject`, `cp:keywords` | yes | `dc:subject`, `meta:keyword` | yes | `docx/src/read/meta.rs`, `write/props.rs` | done |
| Links, bookmarks, notes, contents | yes | yes | yes | yes | yes | `wordmodel/src/link.rs`, `odf/src/text/body/notes.rs`, `body/indexes.rs`, `docx/src/read/toc.rs` | done |
| Tracked changes and comments in the body | yes | yes | yes | yes, with the ODF limits below | yes | `wordmodel/src/review.rs`, `odf/src/text/body/tracked.rs`, `writer/tracked.rs` | done (round 6) |
| Tracked changes on tables, images, sections | no | dropped | no | no | no | `wordmodel/src/review.rs` (changes on rows and cells) | left out: the kit has no change on a block |
| Moved text kept as a move | no | `w:moveFrom` / `w:moveTo` become delete and insert | written as delete and insert | ODF has no move | no | `wordmodel/src/review.rs` (move ranges) | left out: Word still round-trips the text; a move needs a new change kind |
| Comments in headers, footers, notes, text boxes | the runs can sit there | read where the reader walks | not written there | not written there | no | `wordmodel/src/review.rs` | left out: the comment part of our writer does not attach them there |
| Deleted paragraph break, paragraph look change (ODF) | the kit can hold them | yes | yes | ODF has no place for the look before, or for a deleted break | no | `odf/src/text/writer/tracked.rs` (same ODF limit) | left out for ODF; Word drops ODF tracked changes |
| Equations (Office Math, ODF formula) | kept markup, `B_KEPT_EQUATION`, the text shown | `m:oMath`, `m:oMathPara` | as read | `draw:frame` with a MathML object, its folder and replacement picture | as read | `docx/src/read/math.rs`, `write/math.rs`, `wordmodel/src/eq.rs` (an equation model with layout) | kept and shown as text; drawing and editing moved to round 8 (owner, 4 Dec 2026), with Noto Sans Math (OFL-1.1, approved) |
| Content controls (`w:sdt`) | kept markup, `B_FIELD_KEPT_START`/`END`, `B_KEPT_CONTROL` | in a paragraph and around paragraphs; the content stays editable | `w:sdtPr` and `w:sdtEndPr` as read around the content | ODF has none | the content as text | `docx/src/read/sdt.rs`, `write/sdt.rs`, `wordmodel/src/control.rs` | this PR. Around a table or a cell left out: the kit marks paragraphs |
| Building blocks (glossary) | kept part | the glossary part and its tree | written back | n/a | n/a | `docx/src/read/glossary.rs`, `write/glossary.rs` | this PR, as a kept part; Writan does not show them |
| Watermark | `SetWatermark()`, `watermark_format` | VML text shape (`PowerPlusWaterMarkObject`, or centred in the margins) in a header | VML text shape in every header, with the full shape type Word writes (with only the path, as craft-libs writes it, Word counts a second, empty shape) | fontwork `draw:custom-shape` named `PowerPlusWaterMarkObject` | the same in every header | `docx/src/write/watermark.rs`, `read/story/vml.rs`, `odf/src/text/writer/drawing.rs`, `body/drawing.rs`, `wordmodel/src/settings.rs` (`Watermark::frame`) | this PR. Writan draws it behind the text; a picture watermark is left out |
| Right-to-left text (bidi) | `B_RIGHT_TO_LEFT`; the layout uses it as the paragraph level | `w:bidi` | `w:bidi`, and `w:rtl` with `w:lang w:bidi` on Arabic and Hebrew runs | `style:writing-mode="rl-tb"` | yes | `docx/src/write/bidi.rs`, `wordmodel/src/bidi.rs` | this PR |
| Form fields (legacy and ODF text inputs) | kept markup, `B_KEPT_FORM` | `FORMTEXT`, `FORMCHECKBOX`, `FORMDROPDOWN` with `w:ffData`; the value or box shown | as read | `text:text-input`, `text:drop-down` | as read | `wordmodel/src/legacy_form.rs`, `odf/src/text/forms.rs` | this PR, kept and shown; not fillable in Writan. ODF `draw:control` left out: it lives in `office:forms`, a later round |
| SmartArt and diagrams | the fallback picture | `mc:AlternateContent` fallback; the diagram parts are not read | not written | n/a | n/a | `docx/src/read/diagram.rs`, `smart_art.rs`, `wordmodel/src/smart_art.rs` (laid out and drawn) | left out: drawing SmartArt is a layout engine of its own |
| WordArt | the fallback picture | `mc:AlternateContent` fallback | not written | n/a | n/a | `docx/src/read/wordart.rs`, `write/wordart.rs`, `wordmodel/src/wordart.rs` | left out: shaped text needs the shape layout round (#4836) |
| Charts read | a chart block | bar, line, pie with their data | yes | `chart:` objects | yes | `docx/src/read/chart.rs` and `read/chart/*.rs` (many more chart kinds drawn), `odf/src/text/chart.rs` | done for the three kinds; more kinds left out (#4835) |
| Shape, SmartArt, equation, chart we cannot draw | the fallback picture, when Word stored one | `mc:AlternateContent`: a choice with no text and no picture uses the fallback picture | we do not write those objects | n/a | n/a | `docx/tests/it/fixtures.rs` | done (round 1) |
| Freeform shapes | no | the fallback picture | no | no | no | `docx/src/read/freeform.rs`, `wordmodel/src/freeform.rs`, `odf/src/text/path.rs` | left out: a path shape needs the shape round (#4836) |
| Floating pictures: place and wrap | `image_format` (format v6): six wraps, the sides, relative to column or paragraph, margin or page, offsets or an alignment across | `wp:anchor`: `wrapSquare`, `wrapTight`, `wrapThrough` (as Tight), `wrapTopAndBottom`, `wrapNone` with `behindDoc`, `wrapText`, `positionH` and `positionV` (`posOffset`, `align`), the `mc:AlternateContent` fallback | yes; Tight with the picture's rectangle as `wp:wrapPolygon` | `draw:frame` with `svg:x`, `svg:y`, `style:wrap` (and `run-through` with `style:run-through`), `style:wrap-contour`, `style:horizontal-pos`/`-rel`, `style:vertical-pos`/`-rel` | yes | `docx/src/read/story/drawing.rs` (`anchor_float`), `write/story/drawing.rs`, `odf/src/text/frames.rs` (`float_of`, `frame_of`), `wordmodel/src/wrap.rs` (`alpha_outline`) | round 7 (#4831). Floating shapes, text boxes and charts stay where they were (#4836) |
| Page numbers in a saved table of contents and page references | the numbers are not stored: Writan's layout hands them to the translator when it saves | the field result | the page of each heading after a right tab with dots; `PAGEREF` results | the field result | `text:table-of-content-entry-template` with `text:index-entry-page-number`, the numbers in the entries, `text:bookmark-ref` results | `docx/src/write/story/toc.rs`, `odf/src/text/writer/indexes.rs` | round 7 (#4834, #4837) |
| Newspaper columns | `page_setup` `columns`, `column_spacing` (v3) | `w:cols` | yes | `style:columns` | yes | `wordmodel/src/section.rs` | done; round 7 adds the Layout menu and Spacing |
| Word 97-2003 `.doc` | n/a | n/a | n/a | n/a | n/a | `doc-binary`, `cfb` | left out of round 7, to round 8 (owner, 4 Dec 2026) |
| Bibliography | no | citations as their field result (kept) | as read | n/a | n/a | `docx/src/bibliography.rs`, `write/bibliography.rs` | the `CITATION` and `BIBLIOGRAPHY` fields and the sources part are kept (this PR); a source list editor is left out |
| Mail merge | no | `w:mailMerge` kept in the settings with its relationships | as read | n/a | n/a | `docx/src/write/mail_merge.rs` | kept (this PR); running a merge is left out |
| Encrypted DOCX | no | refused | no | n/a | n/a | `docx/src/crypt.rs` (Agile encryption, AES and SHA-512) | left out: needs a password prompt and a reviewed crypto library |
| ODF data styles and table formulas | no | n/a | n/a | the field and cell text | the text | `odf/src/text/datastyle.rs`, `cell_formula.rs` | data styles kept with the fields that name them (this PR); cell formulas left out: the kit has no cell value |
| Flat ODT (`.fodt`) | the same document | n/a | n/a | no | no | `odf/src/text/flat_doc.rs` | left out: the reader takes a ZIP; a second entry point is a later round |
| `text:section` | no section object | n/a | n/a | walked | no | `odf/src/text/body.rs` | left out: the kit has no text section |
| Charts you can edit in Word | a chart block, no workbook | the chart, not the workbook | the chart | the chart | the chart | `odf/src/text/writer/charts.rs`, `docx/src/chart_spec.rs` | left out (#4835): not a small addition |
| ODT package Word can open | n/a | n/a | deflate, version 20, sizes in the local header | n/a | stored `mimetype` first, version 20, sizes in the local header, ASCII names | `odf/src/text/package.rs` (the package); WordCraft `crates/validate/tests/common/raw_zip.rs` | done in this PR (round 1 commit); the Word test is in `CHANGELOG.md` |
| Comment cards inside the default window | n/a | n/a | n/a | n/a | n/a | n/a (the window is Writan's) | done in this PR (round 1 commit); the screenshot is in `CHANGELOG.md` |

## Code review of 4 Dec 2026

`generated/WRITAN-REVIEW-4DEC.md` listed 93 findings in the window (A),
the layout and Document Kit (B) and the translators (C). Fixed in three
commits, except:

- B8, incremental relayout after an edit: needs layout checkpoints per
  block, its own round. A long document still lays out whole after each
  change.
- B31, a reason when an edit factory returns NULL: done in round 8. A
  factory returns an edit whose `InitCheck()` says why it failed, and
  `Do()` returns that; NULL only when memory runs out. Writan shows the
  reason in an alert ("Couldn't make this change"), except `B_BAD_VALUE`,
  a key that does nothing at that place.
- A29: `FontFiles.cpp` stays portable C++ (no `BDirectory`, `BLocker`),
  because the layout test also runs on the build host.

What the page does now: an I-beam over a page and a link cursor with
Command over a link; input methods (the text being composed is drawn at
the caret, in the system font, not yet the document font); dragging past
the edge scrolls; a selection can be dragged and dropped (moved inside
the document, copied with Control or Option, or into another program),
and text, pictures and files can be dropped in. While something is
dragged over the page only the drop caret is drawn again, as in
`BTextView::_DragCaret()`. Comment cards and the inactive selection use
the system colours.

The DOCX and ODT translators are `BaseTranslator`s with a settings view in
DataTranslations. The hostile samples for C1-C8 are in
`distro/apps/writan/test/hostile` (`make_hostile.py`), opened by
`WritanHostileTest`.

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
  does not open the ODT files Writan writes (a ZIP detail from round 1,
  #4864).
- With comments shown, the page and the comment margin are one unit. When
  they fit in the view they stay at the chosen zoom and are centred
  together. When they do not, Writan lowers the zoom until every card is
  inside the view, including the default window with the side panel open.
  Hiding the comments puts the chosen zoom back. Without comments the page
  is unchanged.

## Round 5: spelling and hyphenation

- Spelling as you type, with the Spelling Kit (`libr5spell.so`,
  `docs/LIBR5.md`, "Spelling Kit"): a wavy red line under a misspelt word in
  the body and in table cells. The word being typed is checked when the
  caret leaves it. Tools, "Check spelling as you type" turns it off; the
  choice is kept in Writan's settings.
- A right click on a misspelt word: the suggestions in bold, Add to
  dictionary, Ignore, Language, then Cut, Copy and Paste. Add to dictionary
  writes the personal dictionary that every program shares; Ignore lasts
  until the window is closed.
- Tools, "Next misspelling" (Command-;) selects the next misspelt word after
  the caret, and wraps round to the start once.
- Language: every paragraph is checked in its language. Tools, Language and
  the context menu set it: with a selection, for the selected text; without
  one, for the whole document. "Don't check" (`zxx`) leaves text unchecked.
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
  Writan makes the entries itself. Written as a TOC field in a `w:sdt` with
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
"drawings", "charts", "objects", "page headers"). Writan passes that message
to `Translate()` and shows a `BNote` above the page that names them; it goes
away after the first save.

## Limits in round 4b

- A shape Writan cannot draw (a star, an arrow block, a callout), a group of
  shapes, a drawing canvas, SmartArt and equations are left out, and named
  in the note. Shapes are read and written inline; their place on the page
  is not kept.
- A chart with more than 12 series keeps the first 12; scatter and other
  chart types are left out.
- Bookmark names change to Word's rules when written.
- Word's TOC in its own styles (TOC 1 to 3) is not read; Writan's entries
  take its look.
- A saved table of contents has no page numbers, and a cross-reference to a
  page shows "?", until Word or LibreOffice updates the fields (Word does so
  when it prints or exports a PDF) (#4834).
- A bookmark is a place in Writan. Written to Word it runs to the end of its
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

Word test files: `scripts/writan-docx-samples.ps1` drives Word on Windows to
write a set of `.docx` files and their PDFs into `generated/writan-docx`;
with `-Check` it opens the files Writan wrote in Word.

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
  and Reset.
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
  Image tab sets the size. "Fix position on page" is not there yet.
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
