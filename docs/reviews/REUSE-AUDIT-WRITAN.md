<!--
SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
SPDX-License-Identifier: MIT
-->

# Reuse Audit — Writan, the Document Kit, and the Spelling Kit

Audit of `distro/apps/writan/` (excluding `test/`), `distro/translators/r5document/` (`DocumentText`, `EmbeddedPicture`, `Measure`, `ZipName`, `ZipRead`, `DocumentConfigView`), `distro/doc/` (where relevant to XML/UTF-8/page defaults), and `distro/spelling/` (`SpellChecker`, `AffixDictionary`, `HyphenPatterns`, `R5Spelling.h`) against existing R5 libraries (`libr5ui.so`, `libr5icons.so`, `libr5archive.so`, `libr5admin.so`), shipped R5 code, and the Haiku tree (`/home/nickr/r5os/haiku`). All line numbers reflect `origin/main` (`2a50722011e7`) as of 7 Dec 2026.

**Out of scope (per brief):**
- Hostile-input tests (`distro/apps/writan/test/`).
- The `write_bitmap()` copy in `distro/translators/r5document/EmbeddedPicture.h:89-105` (already tracked and being fixed in PR #5006).
- Imported third-party code (dictionaries, PDFium, `pugixml`, `miniz`).

**Deliberate WordCraft differences (approved 4 Dec 2026 — reason, not findings):**
- `distro/apps/writan/AutoCorrect.h` / `AutoCorrect.cpp` (built-in replacement list, `autocorrect_word()`, `smart_quote()`), `EquationGallery.h` / `EquationGallery.cpp`, `EquationLayout.h` / `EquationLayout.cpp`, `distro/doc/EquationEdit.cpp`, and equation typing/linear-to-built-up conversion in `PageView.cpp:3417-4153` are ported from WordCraft under the 4 Dec 2026 approval (`docs/WRITAN.md:201-205,274,360`). Where they do not match a Haiku widget or helper, that is deliberate.

## Summary

| Area | Findings (`replace` / `partly` / `new shared call`) | `keep` | Total rows |
|---|---|---|---|
| 1. Reading and writing ZIP | 2 (0 `replace`, 1 `partly`, 1 `new shared call`) | 1 | 3 |
| 2. XML | 1 (1 `replace`, 0 `partly`, 0 `new shared call`) | 1 | 2 |
| 3. Text layout, styles and editing | 2 (1 `replace`, 0 `partly`, 1 `new shared call`) | 2 | 4 |
| 4. Pictures | 1 (1 `replace`, 0 `partly`, 0 `new shared call`) | 1 | 2 |
| 5. PDF output | 1 (0 `replace`, 1 `partly`, 0 `new shared call`) | 1 | 2 |
| 6. Units, page sizes, colours, fonts | 4 (1 `replace`, 2 `partly`, 1 `new shared call`) | 1 | 5 |
| 7. Undo, find/replace, clipboard, printing, panels, recent files | 3 (0 `replace`, 2 `partly`, 1 `new shared call`) | 1 | 4 |
| 8. Settings, sizes, dates, plurals, file replace | 1 (0 `replace`, 1 `partly`, 0 `new shared call`) | 2 | 3 |
| 9. The Spelling Kit | 1 (0 `replace`, 1 `partly`, 0 `new shared call`) | 1 | 2 |
| 10. Inside Writan itself | 5 (4 `replace`, 1 `partly`, 0 `new shared call`) | 0 | 5 |
| **Total** | **21** (8 `replace`, 9 `partly`, 4 `new shared call`) | **11** | **32** |

---

## 1. Reading and writing ZIP

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/translators/r5document/ZipName.h:16-37` (`is_safe_part_name()`) — rejects leading `/` or `\`, `.`, `..`, empty segments, Windows drive prefixes, backslashes, and control characters for ODT/DOCX package paths | `distro/archive/add-ons/zip/ZipArchive.cpp:134-160` (`clean_path()`, currently `static` inside the zip add-on; not yet exported in `distro/archive/R5Archive.h`) | **new shared call** — export one path-sanitising call (`r5_archive_clean_path()`) from `libr5archive.so` and use it in both `ZipArchive.cpp` and `r5document` instead of maintaining two path-traversal validators. |
| `distro/translators/r5document/ZipRead.h:81-101` (`zip_extract()`) and `distro/translators/r5document/EmbeddedPicture.h:58-84` — open archives and unpack entries directly via `miniz` (`mz_zip_reader_*`) | `distro/archive/R5Archive.h:208-230,247-276` (`BArchiveKit::BArchive`, `BArchiveWriter`) and `distro/archive/add-ons/zip/ZipArchive.cpp:38-43,474-521` (wraps `miniz` with `BPositionIO` streaming and zip-bomb checks) | **partly** — reading can move to `BArchive` once `BArchive` supports a per-archive decompression budget; writing ODT cannot use `BArchiveWriter` yet because `ZipWriter::Add()` (`ZipArchive.cpp:512`) has no per-entry uncompressed (`store`) flag required for ODT's first `mimetype` entry. |
| `distro/translators/r5document/ZipRead.h:20-77` (`ZipBudget`) — enforces per-part, main-part, image, and total RAM unpacking caps (`DocumentLimits.h`) for untrusted documents | `distro/archive/add-ons/zip/ZipArchive.cpp:38-43` (`kMaxInMemory`, `kKeepFree`, `kMaxEntries`) | **keep** — document translators need strict in-memory part/image budgets separate from `archivefs`'s `/tmp` disk-space guard. |

---

## 2. XML

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/doc/EquationMathML.cpp:58-83,512` (`xml_char_ok()`, `esc()`, string concatenation `<math xmlns=...>`) and `distro/doc/EquationOMML.cpp:615-655` (`W::xml_char_ok()`, `W::esc()`, `W::attrs()`) — two hand-rolled XML 1.0 character filters, entity escapers, and tag writers | `src/libs/pugixml/pugixml.hpp` (`pugi::xml_document::save()`, already `#include`d in both files at `EquationMathML.cpp:34` and `EquationOMML.cpp:34`, and used for XML writing in `distro/translators/docx/DOCXWriter.cpp:164-176`) | **replace** — build MathML and OMML output with `pugi::xml_document` (or share one XML-1.0 character scrubber) instead of maintaining two hand-rolled XML serializers beside `pugixml`. |
| `distro/translators/docx/DOCXReader.cpp:525`, `DOCXWriter.cpp:164`, `distro/translators/odt/ODTReader.cpp:352`, `distro/doc/EquationMathML.cpp:1126`, `EquationOMML.cpp:575` — XML parsing (and DOCX writing) via `pugixml` | HaikuPorts ships `expat` and `libxml2` (`build/jam/repositories/HaikuPorts/x86_64:65,177`); R5 ships `pugixml` (MIT) in `src/libs/pugixml/` | **keep** — all XML reading across the Document Kit and translators already uses the single in-tree MIT `pugixml` library rather than a hand-written parser. |

---

## 3. Text layout, styles and editing

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/apps/writan/CharacterView.{h,cpp}` (952 lines), `UnicodeBlocks.{h,cpp}` (439 lines), `UnicodeBlockView.{h,cpp}` (225 lines) — 6 files / 1,616 lines copied verbatim from Haiku's CharacterMap for `SymbolWindow.cpp:100-112` | Haiku `src/apps/charactermap/CharacterView.cpp:1`, `UnicodeBlocks.cpp:1`, `UnicodeBlockView.cpp:1` | **new shared call** — 1,616 lines of CharacterMap were copied into Writan (with minor additions like `SetChooseCommands`); extract a shared Unicode character/symbol picker into `libr5ui.so` (or share the sources) so CharacterMap and Writan do not drift. |
| `distro/apps/writan/DocumentLayout.cpp:470-531` (`utf8_put()`, `utf8_get()`) and `distro/apps/writan/TextLayout.cpp:67-107` (`decode()`) — hand-rolled UTF-8 encoder and two hand-rolled UTF-8 decoders | Haiku `headers/os/locale/UnicodeChar.h:352-354` (`BUnicodeChar::ToUTF8()`, `FromUTF8()`, already used in `WritanWindow.cpp:3362`) and ICU `unicode/utf8.h` (`U8_NEXT`/`U8_APPEND`, already linked in `distro/apps/writan/Jamfile:53`) | **replace** — use ICU `U8_NEXT`/`U8_APPEND` (for portable host-tested `TextLayout.cpp`) and `BUnicodeChar::FromUTF8`/`ToUTF8` (in `DocumentLayout.cpp`) instead of hand-rolling UTF-8 bit masks. |
| `distro/apps/writan/TextLayout.cpp:1-1487` and `DocumentLayout.cpp:764-804` — HarfBuzz shaping, ICU line/bidi breaks, and `BShape` glyph-outline cache | Haiku `headers/os/interface/TextView.h:227`, `headers/os/interface/Font.h:271` (`BFont::GetGlyphShapes()`), `headers/os/interface/Shape.h:44` (`BShape`), `src/apps/stylededit/StyledEditView.cpp` | **keep** — deliberate design (`docs/design/WRITAN.md:17,84,112`): `BTextView` cannot lay out pages, columns, tables, or HarfBuzz shaping, and `DocumentLayout` already draws through `BView::DrawString()` and `BShape`. |
| `distro/translators/r5document/DocumentText.cpp:135-312` (`read_styled_text()`, `write_document()`) — reads and writes flattened `B_STYLED_TEXT_FORMAT` / `STYL` run arrays directly | Haiku `headers/os/interface/TextView.h:227-229` (`BTextView::FlattenRunArray()`, `UnflattenRunArray()`) and `headers/os/translation/TranslationUtils.h:59` (`PutStyledText()`) | **keep** — deliberate headless requirement (`DocumentText.cpp:171,221`, round 8 N26): translators run without `app_server`, which `BFont` and `BTextView::UnflattenRunArray()` require. |

---

## 4. Pictures

*(Note: `EmbeddedPicture.h:89-105` `write_bitmap()` is already being fixed in PR #5006 and is omitted here.)*

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/apps/writan/WritanWindow.cpp:213-283` (`write_preview()`) — renders page 1 to a 128×128 `BBitmap`, encodes WebP via `BBitmapStream` + `BTranslatorRoster`, and manually writes `Media:Thumbnail` and `Media:Thumbnail:CreationTime` attributes | `distro/icons/R5Thumbnails.cpp:354-410` (`r5_file_set_thumbnail()` in `libr5icons.so`, `<R5Icons.h>`, already linked by Writan and called right above at `WritanWindow.cpp:256` for `r5_bitmap_has_visible_pixel()`) | **replace** — lines 264-282 duplicate `r5_file_set_thumbnail()` and miss its fallback to `~/config/cache/thumbnails` on non-BFS volumes; render the 128×128 bitmap and call `r5_file_set_thumbnail(path, &bitmap)`. |
| `distro/apps/writan/DocumentLayout.cpp:1927`, `WritanWindow.cpp:3699,4018`, `distro/translators/r5document/EmbeddedPicture.h:80` — decode embedded and inserted images | Haiku `headers/os/translation/TranslationUtils.h:47` (`BTranslationUtils::GetBitmap()`) | **keep** — already decodes all pictures through the Translation Kit. |

---

## 5. PDF output

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/apps/writan/WritanWindow.cpp:111,441-462` (`find_pdf_printer()`) — walks `B_USER_PRINTERS_DIRECTORY` and checks each folder's `"Driver Name"` attribute against `"PDF Writer"` | Haiku `headers/private/print/PrinterRoster.h:26-33` (`BPrinterRoster::GetNextPrinter()`) and `headers/private/print/Printer.h:51` (`BPrinter::Driver()`) | **partly** — `BPrinterRoster` is private, so Writan avoids private print linkage, but any R5 app adding "Save as PDF" will repeat this 22-line directory scan; worth a small shared helper (see "Shared calls that are missing"). |
| `distro/apps/writan/WritanWindow.cpp:2249-2298` (`_Print(bool pdf)`) — configures `BPrintJob`, selects the `"PDF Writer"` printer when `pdf` is true, and spools pages via `job.DrawView()` | Haiku `headers/os/interface/PrintJob.h:26` (`BPrintJob`) and R5's Save as PDF (`distro/print/pdfwriter/PDFlibHaru.cpp:231`, PR #4736) | **keep** — already reuses `BPrintJob` and R5's `PDF Writer` with no hand-rolled PDF generator. |

---

## 6. Units and measures, page sizes, colours, fonts, font list

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/apps/writan/Preferences.cpp:336-347` (`writan_format_length()`) — formats lengths with `snprintf("%g")` (always `.` decimal point, ignoring locale) | Haiku `headers/os/locale/NumberFormat.h:21` (`BNumberFormat`, already used 12 lines above in `Preferences.cpp:324` for `writan_format_point_size()`) | **replace** — format lengths with `BNumberFormat` so decimal separators follow the user's locale consistently with point sizes. |
| `distro/apps/writan/FontFiles.cpp:96-160` (`_AddDirectory()`, `_AddFile()`) — recursively scans font directories and reads OpenType `name` tables to map family/style to font file paths for HarfBuzz | `distro/print/pdfwriter/Fonts.cpp:258-550` (implements the same font-directory scan and TrueType `name`-table lookup for libharu); Haiku `headers/os/interface/Font.h:196,330` (`BFont` does not expose font file paths) | **new shared call** — because `BFont` hides font file paths, both Writan and PDF Writer independently scan `/system/data/fonts`; a shared font-file resolver would eliminate both copies. |
| `distro/apps/writan/Preferences.cpp:47-53` (`SetDefaults()`) — chooses inches vs centimeters from a hardcoded 6-country list (`US`, `CA`, `MX`, `PH`, `CL`, `CO`) | Haiku `headers/os/locale/FormattingConventions.h:36,114` (`BFormattingConventions::MeasurementKind()`, `B_METRIC` / `B_US`) | **partly** — use `conventions.MeasurementKind() == B_US` for `units` (Canada, Mexico, Colombia, and the Philippines use Letter paper with metric units); keep the country check only for `letter`. |
| `distro/apps/writan/SidePanel.cpp:104-107` (`kPageSizes`: A4, Letter, A5, Legal) and `distro/doc/DocumentDefs.cpp:40-59` (`default_page_setup()`) — duplicate A4 (595×842) and Letter (612×792) dimensions | Haiku `headers/libs/print/libprint/JobData.h:66-75` (`kLetter`, `kA4`, print-driver internal) | **partly** — `JobData.h` is not public to apps, so keeping paper sizes in R5 is fine, but A4/Letter constants should live once in `BDocumentKit` (`DocumentDefs.h`) rather than in both `DocumentDefs.cpp` and `SidePanel.cpp`. |
| `distro/translators/r5document/Measure.h:17-42` (`finite_measure()`, `round_measure()`), `distro/apps/writan/SidePanel.cpp:193-208` (`fill_font_menu()`), `SidePanel.cpp:443,1098,1384-1386` (`BColorDots`) | Haiku `headers/os/interface/Font.h:330-331` (`count_font_families()`, `get_font_family()`, same pattern as `src/apps/stylededit/StyledEditWindow.cpp:1224`), `distro/ui/ColorDots.h` (`BColorDots`) | **keep** — already uses `count_font_families()`/`get_font_family()` and `libr5ui`'s `BColorDots`; `Measure.h` is a small translator bounds-safety helper with no Haiku equivalent. |

---

## 7. Undo, find and replace, clipboard, printing, open and save panels, recent files

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/apps/writan/SavePanel.cpp:142-301` (`SavePanel`) — subclasses `BFilePanel` + `BHandler`, looks up private Tracker child views (`"text view"`, `"cancel button"`, `"PoseView"`, `"CountVw"`) to insert a Format `BMenuField` on the button row | Haiku `headers/os/storage/FilePanel.h:41` (`BFilePanel` has no format menu); pattern copied from Haiku `src/apps/icon-o-matic/gui/SavePanel.cpp` (cited at `SavePanel.cpp:8`) | **new shared call** — move a generic format-picker save panel into `libr5ui.so` so every multi-format R5 app does not depend on brittle `FindView()` layout surgery inside `BFilePanel`. |
| `distro/apps/writan/WritanWindow.cpp:887` (`File > Open…`) — flat `BMenuItem` with no recent-documents submenu | Haiku `headers/os/be_apps/Tracker/RecentItems.h:111` (`BRecentFilesList::NewFileListMenu()`, used in `src/apps/stylededit/StyledEditWindow.cpp:1182`) | **partly** — Writan already calls `be_roster->AddToRecentDocuments()` (`WritanWindow.cpp:594,1813,1901`), so attaching `BRecentFilesList::NewFileListMenu()` to `Open…` gives the standard BeOS recent-files submenu for free. |
| `distro/apps/writan/Chrome.cpp:137-187` (`ToolbarSeparator`) — custom 50-line view drawing a vertical 1 px hairline in the toolbar and find bar | Haiku `headers/os/interface/SeparatorView.h:15` (`BSeparatorView(B_VERTICAL)`) | **partly** — `BSeparatorView` already draws vertical separators; `ToolbarSeparator` only differs by drawing with `B_OP_ALPHA` over frosted glass (same reason `ChromeMenuBar` at `Chrome.cpp:101` and `GlassSlider` at `Chrome.cpp:266` exist). |
| `distro/apps/writan/PageView.cpp:1360-1447` (`Copy`/`Cut`/`Paste` via `be_clipboard` + `BTextView::FlattenRunArray`), `WritanApp.cpp:412` & `WritanWindow.cpp:2880` (`BFilePanel`), `Chrome.cpp:834-929` (inline `FindBar`), `distro/doc/EditHistory.cpp` (unlimited undo) | Haiku `headers/os/app/Clipboard.h:23`, `headers/os/storage/FilePanel.h:41`, `headers/os/app/Roster.h:136`, `src/apps/stylededit/FindWindow.cpp` | **keep** — already uses `be_clipboard`, `BFilePanel`, and `BRoster`; inline `FindBar` and command-based `BEditHistory` are required by `docs/design/WRITAN.md:29,85`. |

---

## 8. Settings, sizes, dates, plurals, file replace

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/spelling/SpellChecker.cpp:220-244` (`write_personal()`) — overwrites `~/config/settings/spelling/personal` directly with `BFile(B_WRITE_ONLY \| B_CREATE_FILE \| B_ERASE_FILE)` (non-atomic) | `distro/ui/R5UI.h:131` (`r5_replace_file()`) | **partly** — `libr5spell.so` does not link `libr5ui.so` (`distro/spelling/Jamfile:17`), repeating the same layering gap as `libr5archive.so` (`REUSE-AUDIT-2026-W49.md:35`); once atomic file replace lives in a non-UI library, `write_personal()` should use it. |
| `distro/apps/writan/Preferences.cpp:266-280` (`writan_account_name()`) — reads `getpwuid(geteuid())` and parses the first comma-separated field of `pw_gecos` | No public helper in `distro/admin/R5Admin.h` or Haiku kits | **keep** — nothing shipped provides this yet; candidate for a shared helper if other apps need the current user's display name. |
| `distro/apps/writan/Preferences.cpp:233`, `WritanWindow.cpp:1705,1999` (`r5_replace_file`/`r5_replace_file_typed`); `WritanSettingsWindow.cpp:63` (`BSettingsWindow`); `WritanApp.cpp:364` (`BAboutPanel`); `Chrome.cpp:808,821,921` (`BStringFormat`, `BNumberFormat`); `DocumentLayout.cpp:1178-1179`, `PageView.cpp:2655`, `Templates.cpp:147` (`BDateFormat`, `BTimeFormat`, `BDateTimeFormat`) | `distro/ui/R5UI.h:131`, `distro/ui/SettingsWindow.h`, `distro/ui/AboutPanel.h`, Haiku `headers/os/locale/StringFormat.h:25`, `DateFormat.h:40`, `TimeFormat.h:19`, `DateTimeFormat.h:31`, `NumberFormat.h:21` | **keep** — Writan already reuses all of these R5 and Haiku APIs properly (Writan does not display file byte sizes, so `string_for_size()` is not applicable). |

---

## 9. The Spelling Kit

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/spelling/AffixDictionary.cpp:172-283` (`Decode()`, `Encode()`, `ToLower()`, `ToUpper()`) — hand-rolled UTF-8 codec and manual case tables covering only Basic Latin, Latin-1, Latin Extended-A, and Greek | Haiku `headers/os/locale/UnicodeChar.h:346-354` (`BUnicodeChar::ToLower()`, `ToUpper()`, `FromUTF8()`, `ToUTF8()`, already used in `SpellChecker.cpp:250`) and ICU (`u_tolower`/`u_toupper`, `U8_NEXT`/`U8_APPEND`) | **partly** — `AffixDictionary.cpp` avoids `BUnicodeChar` so host unit tests compile without the Be API, but ICU is available on both host and Haiku and handles full Unicode casing instead of a partial Latin/Greek table. |
| `distro/spelling/SpellChecker.cpp`, `AffixDictionary.cpp`, `HyphenPatterns.cpp`, `R5Spelling.h` — MIT Hunspell-format dictionary reader and Liang TeX hyphenator | Nothing in Haiku (`/home/nickr/r5os/haiku/headers/os/`) or HaikuPorts (`build/jam/repositories/HaikuPorts/x86_64`) | **keep** — neither Haiku nor the R5 image ships a spelling or hyphenation library, and Hunspell itself is MPL/GPL/LGPL (`docs/design/WRITAN.md:104`). |

---

## 10. Inside Writan itself

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| Hand-rolled UTF-8 encode/decode written **4 times** inside Writan and the Document Kit (5 times including `AffixDictionary.cpp:172-229`): `DocumentLayout.cpp:470-531` (`utf8_put`, `utf8_get`), `TextLayout.cpp:67-107` (`decode`), `distro/doc/EquationTree.cpp:992-1076` (`FromUTF8`, `ToUTF8`), and `CharacterView.cpp:184-212` (`UnicodeToUTF8`) | `distro/apps/writan/WritanWindow.cpp:3362` (`BUnicodeChar::FromUTF8`), `AutoCorrect.cpp:89` (`icu::UnicodeString::fromUTF8`), and Haiku `headers/os/locale/UnicodeChar.h:352-354` | **replace** — consolidate onto `BUnicodeChar` / ICU `U8_NEXT`/`U8_APPEND` (or one shared internal UTF-8 helper) instead of keeping 4–5 separate codecs with differing overlong/surrogate handling. |
| `distro/apps/writan/Chrome.cpp:483,567` (`72.0f / 2.54f`, `72.0f / 2.54f / 4`) and `distro/doc/DocumentDefs.cpp:53` (`2.5f / 2.54f * 72.0f`) — repeat point/unit conversion constants inline | `distro/apps/writan/Preferences.cpp:293-303,371` (`points_per_unit()`, currently `static` in `Preferences.cpp`) | **replace** — expose `writan_points_per_unit()` in `Preferences.h` (or put point-conversion helpers in `Measure.h`) and use it in `Chrome.cpp`. |
| `distro/apps/writan/WritanWindow.cpp:2878-2883` and `WritanWindow.cpp:3999-4004` — identical 6-line lazy construction of `fImagePanel = new BFilePanel(B_OPEN_PANEL, ..., image_ref_filter())` | Same file (`WritanWindow.cpp:2878` vs `WritanWindow.cpp:3999`) | **replace** — extract a small `_EnsureImagePanel()` helper in `WritanWindow`. |
| `distro/apps/writan/FontFiles.cpp:25-41` (`lower()`, `ends_with()`) vs `distro/apps/writan/AutoCorrect.cpp:103-110,200-204` (`lower()`, `ends_with()`) — small string helpers duplicated across files | C++20 `std::string::ends_with()` (C++20 is enabled per `docs/design/WRITAN.md:100`; note `FontFiles.cpp:35` is case-insensitive while `AutoCorrect.cpp:200` is case-sensitive) | **replace** — drop the case-sensitive `ends_with()` in favour of C++20 `std::string::ends_with()`. |
| `distro/apps/writan/TextLayout.cpp:1421-1427` (`is_word_character()` using ICU `u_isalnum`/ideographic/alphabetic) vs `distro/apps/writan/WritanWindow.cpp:3349-3352` (`is_word_character()` using `'_'` + `BUnicodeChar`) vs `distro/spelling/SpellChecker.cpp:248-253` (`is_word_character()` using `BUnicodeChar` + `extra`) | Three separate definitions across `TextLayout.cpp`, `WritanWindow.cpp`, and `SpellChecker.cpp` | **partly** — `SpellChecker.cpp` needs dictionary-specific `extra` characters, but word navigation (`TextLayout.cpp`) and whole-word search (`WritanWindow.cpp`) should share one consistent definition. |

---

## What is genuinely new and fine

- **Document Kit (`distro/doc/`, `libr5doc.so`)**: `BDocument`, `BSection`, `BFlow`, `BParagraph`, `BTextRun`, `BStyle`, `BTable`, `BImageBlock`, `BShapeBlock`, `BChartBlock`, `BContentsBlock`, `BDocumentEdit`, and unlimited `BEditHistory` are cleanly designed in BeOS/Haiku kit style and fill a real gap (`B_STYLED_TEXT_FORMAT` has no pages, tables, styles, or objects).
- **HarfBuzz + ICU text layout (`TextLayout.cpp`, `DocumentLayout.cpp`)**: Cleanly separated portable shaping/line-breaking (`TextLayout.cpp`) and BeOS page rendering (`DocumentLayout.cpp`) using `BView::DrawString()` for simple runs and `BShape` outlines for complex scripts.
- **Document translators (`distro/translators/r5document/DocumentConfigView.cpp`, `Measure.h`)**: Lightweight, clean `BView` config panel and NaN/overflow-safe length helpers shared across the document translators; `DocumentText.cpp` intentionally stays headless (no `app_server`).
- **UI Kit reuse in Writan**: Writan already reuses `BSettingsWindow`, `BAboutPanel`, `BSegmentedControl`, `BColorDots`, `BColorPicker`, `BToolButton`, `BTextField`, `BCardStrip`, `BNote`, `set_window_glass()`, `r5_replace_file()`, `r5_replace_file_typed()`, `r5_bitmap_has_visible_pixel()`, `BDateFormat`, `BTimeFormat`, `BDateTimeFormat`, `BStringFormat`, `BNumberFormat`, `BTranslationUtils::GetBitmap()`, `BPrintJob`, `be_clipboard`, and `be_roster->AddToRecentDocuments()`.
- **Spelling Kit (`distro/spelling/`, `libr5spell.so`)**: Clean MIT Hunspell-format and Liang TeX hyphenation implementation with BeOS-idiomatic `BSpellChecker`, `BHyphenator`, `BPathFinder` dictionary discovery, and `r5_spell_draw_underline()`.
- **Charts, Ruler, Templates (`ChartDrawing.cpp`, `ChartDataWindow.cpp`, `Templates.cpp`, `Chrome.cpp` `RulerView`)**: Genuinely new word-processor features with no Haiku equivalent (`Templates.cpp` reuses `BCardStrip` and `BDateFormat`).

---

## Shared calls that are missing

Helpers that Writan (or its translators/kits) wrote because neither Haiku nor `libr5*` provides them yet, and that other R5 programs will need too:

1. **Archive path sanitiser (`r5_archive_clean_path()`) in `libr5archive.so`**: Needed by `ZipArchive.cpp:134`, `ZipName.h:16`, and every future archive or package format (tar, 7z, EPUB, ODT, DOCX).
2. **Format-picker save panel (`BAppearanceKit::BFormatSavePanel`) in `libr5ui.so`**: `SavePanel.cpp:142-301` reproduces Haiku Icon-O-Matic's fragile `FindView()` surgery on `BFilePanel` to put a format `BMenuField` on the button row. Any R5 app saving multiple translator formats (Writan, image editors, audio/chart tools) needs this once in `libr5ui.so`.
3. **Unicode character / symbol picker (`BAppearanceKit::BSymbolPicker` or shared CharacterMap views) in `libr5ui.so`**: Writan copied 1,616 lines (`CharacterView`, `UnicodeBlocks`, `UnicodeBlockView`) from Haiku's `CharacterMap` because they are app-private. Sharing them in `libr5ui.so` avoids duplicating 6 files.
4. **Font-file path resolver (`r5_font_find_file()` or similar)**: Both Writan (`FontFiles.cpp:96-160`, for HarfBuzz) and PDF Writer (`distro/print/pdfwriter/Fonts.cpp:258-550`, for libharu) independently scan font directories and parse OpenType `name` tables because `BFont` does not expose font file paths.
5. **Non-UI atomic file replace (`r5_replace_file()` moved/duplicated out of `libr5ui.so`)**: `libr5spell.so` (`SpellChecker.cpp:220-244`), `libr5archive.so` (`R5Archive.cpp:1110-1135`), and `net_server` (`SLAACClient.cpp:133-151`) cannot link `libr5ui.so`, so they either fall back to non-atomic `BFile(B_ERASE_FILE)` or hand-roll temp-file/sync/rename loops.
6. **PDF printer lookup (`r5_find_pdf_printer()`)**: `WritanWindow.cpp:441-462` walks `B_USER_PRINTERS_DIRECTORY` for `"PDF Writer"`. Any R5 app offering a direct "Save as PDF…" menu item needs the same lookup.
7. **Glass-aware standard controls (`ChromeMenuBar`, `GlassSlider`, `ToolbarSeparator`)**: `Chrome.cpp:101-280` wraps `BMenuBar`, `BSlider`, and a separator solely so they do not paint opaque `B_OP_COPY` rectangles over frosted glass. If more apps adopt frosted glass, `BAppearanceKit` should handle this centrally.
