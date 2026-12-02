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

## Settings

The settings are a flattened `BMessage` in
`~/config/settings/Quill/Quill_settings`. The Settings window is a
`BSettingsWindow` with two pages. General: page size (A4 or Letter), units,
font and size for new documents. Files: "Save automatically". The page icons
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
L/E/R/J (alignment), ] and [ (indent), + and − (zoom), 0 (actual size),
Shift + and Shift − (font size), comma (Settings). Option or Control with an
arrow moves by word. Shift+Enter is a line break.

## Print and PDF

Print uses the Interface Kit's `BPrintJob`. Save as PDF uses the same job with
the "Save as PDF" printer (PDF Writer). The paper size of a printed page comes
from the printer settings, not from the document.

## Limits in round 1

- No input methods.
- Styles, tables, images, lists and find are shown gray.
- ODT lists and tables come in as plain paragraphs.
- Glass, Print and Save as PDF were built, not yet checked on a running
  system.
