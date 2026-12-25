# PDF Writer in R5

The driver of the "Save as PDF" printer (issue #4725, `docs/PRINTERS.md`).

- Source: https://github.com/HaikuArchives/PDFWriter, commit
  `ec11100d870e967d04fd1b89bc6964beddbe0122` (HaikuPorts `pdfwriter-1.0`).
  MIT; `RegExp.*` is under the Open Tracker License. `README.Haiku` is the
  project's own README.
- PDFlib Lite, which PDF Writer was written for, is not open source and is
  not used. `PDFlibHaru.cpp` gives PDF Writer the PDFlib calls it uses, on
  libharu 2.4.6 (`distro/print/libharu`, Zlib). Patterns are not drawn;
  see the header of `PDFlibHaru.h`.
- Underline and strikeout are drawn by `PDFWriter::DrawString()` as a
  line at the place and width the screen uses (`SkiaText.cpp`,
  `_DrawTextLines()`), from the start to the end of the string.
- Text goes to the font as UTF-8 and the TrueType font is embedded, so every
  script that font contains comes out as text. A font libharu cannot embed
  (Type 1, OpenType CFF, including the CFF2 Noto Sans CJK JP file) is drawn
  as glyph outlines, the same face the screen used. A character the font
  does not have uses the screen's fallback fonts. Helvetica is only used
  when no font is installed.
- Shapes and glyph outlines are drawn by `PDFWriter::DrawShapeAtPen()`: the
  points count from the pen, and every contour is painted together, as on the
  screen. A picture holds the font's shear in radians from upright and its
  rotation in degrees. `scripts/test-pdf-shapes.sh` checks the coordinates on
  the build host. Arcs of a shape (`BShape::ArcTo()`) and shapes filled with a
  gradient are not drawn.
- A job can have a paper for each page: `paper_rect` and `printable_rect` hold
  one rectangle per printed page then, in order. With one rectangle, every
  page gets that one. Writan uses it for documents with sections of different
  sizes.
- A printer with no transport writes the PDF into the Documents folder of
  the account that printed, named after the document ("Name 2.pdf" when
  the name is taken), owned by that account (`SaveToDocuments.cpp`). The
  file is made through an open folder with `O_NOFOLLOW` and `O_EXCL`,
  because print_server runs the driver as uid 0 for everyone. Then
  "Saved as PDF" is notified; a click opens the PDF.
- Temporary pictures go to a folder of its own (`mkdtemp`, mode 0700), not a
  shared `/tmp/PDFWriter`.

The image ships the add-on and the "Save as PDF" printer
(`scripts/apply-print-pdf.py`).
