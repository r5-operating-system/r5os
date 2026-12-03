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
| Plain text and RTF translators, now on the Document Kit | `distro/translators/{stxt,rtf,r5document}` | as before |
| HarfBuzz, pugixml, miniz (static) | `distro/third_party` | inside Quill and the ODT translator |
| Noto Sans Arabic and Hebrew | `distro/fonts/noto` | both (`haiku` package) |

`scripts/apply-quill.py` copies these into the tree and adds the Jam lines.
No string patch of Haiku C++. The layout test `QuillLayoutTest`
(`distro/apps/quill/test`) is not in the image.

## Files

- Every file goes through `BTranslatorRoster`. Quill has no reader or writer
  of its own. The base format is the Document Kit's (`R5DC`, a 16-byte
  header and a flattened `BMessage`); Quill reads it directly.
- The default format is ODT. Save as picks the format by the extension the
  person types (`.odt`, `.rtf`, `.txt`, `.r5doc`); no extension gives ODT and
  adds `.odt`.
- Save writes back in the format the file was opened in. When no translator
  writes that format, Save opens Save as.
- `.txt` keeps the text only. ODT lists and tables are read as plain
  paragraphs in round 1.
- `.rtf` opens in Quill (Quill is the preferred program of `text/rtf`).
  `.txt` stays with StyledEdit.

## Types and attributes

On its first start Quill installs, once (`typesVersion` 1 in the settings):
the R5 document type `application/x-vnd.R5-document` with a sniffer on `R5DC`,
`application/vnd.oasis.opendocument.text` with a sniffer, and Quill as the
preferred program of `text/rtf`. All three get the attribute list below, so
Tracker can show the columns.

Each save writes these attributes: `Title`, `Author`, `Pages`, `Words`,
`Language`, `Status` (names in `<document/DocumentDefs.h>`, `R5_DOCUMENT_ATTR_*`).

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
