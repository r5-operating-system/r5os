#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write a tar of small test PDFs for the PDF translator check in QEMU
(scripts/pdf-thumbnails-guest.sh). Written by hand, no PDF library:

  a-poster.pdf      A4 portrait, coloured shapes and text in Helvetica (a
                    base-14 font, so PDFium's built-in font draws it)
  b-two-pages.pdf   two landscape pages: blue "Page 1", green "Page 2"
  c-broken.pdf      a PDF header followed by noise
  d-cut.pdf         a-poster.pdf cut off in the middle
  e-not-a-pdf.pdf   a text file named .pdf

Usage: scripts/pdf-test-files.py OUT.tar
"""

import io
import random
import sys
import tarfile


def pdf(pages):
    """pages: list of (width, height, content stream bytes)."""
    objects = []

    def add(body):
        objects.append(body)
        return len(objects)

    font = add(b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>")
    pages_id = len(objects) + 1 + 2 * len(pages)
    kids = []
    for width, height, stream in pages:
        content = add(b"<< /Length %d >>\nstream\n" % len(stream) + stream
                      + b"\nendstream")
        kids.append(add(b"<< /Type /Page /Parent %d 0 R /MediaBox [0 0 %d %d]"
                        b" /Resources << /Font << /F1 %d 0 R >> >>"
                        b" /Contents %d 0 R >>"
                        % (pages_id, width, height, font, content)))
    assert add(b"<< /Type /Pages /Kids [%s] /Count %d >>" % (
        b" ".join(b"%d 0 R" % k for k in kids), len(kids))) == pages_id
    catalog = add(b"<< /Type /Catalog /Pages %d 0 R >>" % pages_id)

    out = io.BytesIO()
    out.write(b"%PDF-1.7\n%\xe2\xe3\xcf\xd3\n")
    offsets = []
    for number, body in enumerate(objects, 1):
        offsets.append(out.tell())
        out.write(b"%d 0 obj\n" % number + body + b"\nendobj\n")
    xref = out.tell()
    out.write(b"xref\n0 %d\n0000000000 65535 f \n" % (len(objects) + 1))
    for offset in offsets:
        out.write(b"%010d 00000 n \n" % offset)
    out.write(b"trailer\n<< /Size %d /Root %d 0 R >>\nstartxref\n%d\n%%%%EOF\n"
              % (len(objects) + 1, catalog, xref))
    return out.getvalue()


def poster():
    return (595, 842, b"""
0.97 0.85 0.20 rg 0 642 595 200 re f
0.84 0.23 0.18 rg 60 360 220 220 re f
0.17 0.42 0.84 rg 315 360 220 220 re f
0.12 0.62 0.33 rg 297 180 m 420 40 l 174 40 l f
0 0 0 rg BT /F1 72 Tf 60 700 Td (R5 PDF) Tj ET
BT /F1 24 Tf 60 300 Td (First page, drawn by PDFium) Tj ET
""")


def page(number, colour):
    return (842, 595, b"""
%s rg 0 0 842 595 re f
1 1 1 rg BT /F1 120 Tf 160 250 Td (Page %d) Tj ET
""" % (colour, number))


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    random.seed(4903)
    a = pdf([poster()])
    files = {
        "a-poster.pdf": a,
        "b-two-pages.pdf": pdf([page(1, b"0.17 0.42 0.84"),
                                page(2, b"0.12 0.62 0.33")]),
        "c-broken.pdf": b"%PDF-1.7\n" + bytes(random.getrandbits(8)
                                              for _ in range(4096)),
        "d-cut.pdf": a[:len(a) // 2],
        "e-not-a-pdf.pdf": b"This is a text file with a .pdf name.\n",
    }
    with tarfile.open(sys.argv[1], "w") as tar:
        for name, data in files.items():
            info = tarfile.TarInfo("pdf/" + name)
            info.size = len(data)
            info.mode = 0o644
            tar.addfile(info, io.BytesIO(data))
    print("wrote", sys.argv[1], ", ".join(files))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
