#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Write the small hostile files WritanHostileTest opens.

One file per reader finding that can be expressed without a Haiku
BMessage. The NaN geometry file is built by the test on R5, because it
has to be a real flattened document.
"""

import pathlib
import zipfile
import io


HERE = pathlib.Path(__file__).resolve().parent / "hostile"


def write(name, data):
    path = HERE / name
    path.write_bytes(data)
    print(f"{name} {len(data)}")


def zip_bytes(parts, stored_first=None):
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, "w") as archive:
        if stored_first is not None:
            info = zipfile.ZipInfo(stored_first[0])
            info.compress_type = zipfile.ZIP_STORED
            archive.writestr(info, stored_first[1])
        for name, data in parts:
            archive.writestr(name, data, compress_type=zipfile.ZIP_DEFLATED)
    return buffer.getvalue()


ODT_MIME = ("mimetype", b"application/vnd.oasis.opendocument.text")
ODT_MANIFEST = (
    "META-INF/manifest.xml",
    b"""<?xml version="1.0" encoding="UTF-8"?>
<manifest:manifest xmlns:manifest="urn:oasis:names:tc:opendocument:xmlns:manifest:1.0">
 <manifest:file-entry manifest:full-path="/" manifest:media-type="application/vnd.oasis.opendocument.text"/>
 <manifest:file-entry manifest:full-path="content.xml" manifest:media-type="text/xml"/>
</manifest:manifest>
""",
)


def odt(content):
    return zip_bytes([ODT_MANIFEST, ("content.xml", content)], ODT_MIME)


def odt_content(body):
    return (
        '<?xml version="1.0" encoding="UTF-8"?>'
        '<office:document-content'
        ' xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"'
        ' xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"'
        ' xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0"'
        ' office:version="1.3">'
        "<office:body><office:text>" + body + "</office:text></office:body>"
        "</office:document-content>"
    ).encode("utf-8")


DOCX_TYPES = (
    "[Content_Types].xml",
    b"""<?xml version="1.0" encoding="UTF-8"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
 <Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>
 <Default Extension="xml" ContentType="application/xml"/>
 <Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/>
</Types>
""",
)
DOCX_RELS = (
    "_rels/.rels",
    b"""<?xml version="1.0" encoding="UTF-8"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
 <Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/>
</Relationships>
""",
)


def docx(document):
    return zip_bytes([DOCX_TYPES, DOCX_RELS, ("word/document.xml", document)])


def docx_body(body):
    return (
        '<?xml version="1.0" encoding="UTF-8"?>'
        '<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"'
        ' xmlns:mc="http://schemas.openxmlformats.org/markup-compatibility/2006">'
        "<w:body>" + body + "</w:body></w:document>"
    ).encode("utf-8")


def main():
    HERE.mkdir(parents=True, exist_ok=True)
    write("tiny.odt", odt(odt_content("<text:p>Hello</text:p>")))
    write("tiny.docx", docx(docx_body("<w:p><w:r><w:t>Hello</w:t></w:r></w:p>")))
    write("tiny.rtf", b"{\\rtf1 Hello}")
    write("dash.rtf", b"{\\rtf1 \\b-hello}")

    # A real zip of zeros whose recorded size is past the part cap.
    bomb = b"\0" * (33 * 1024 * 1024)
    write("zipbomb.odt", odt(bomb))
    write("zipbomb.docx", docx(bomb))

    deep = "<table:table-row-group>" * 300
    deep += "<table:table-row><table:table-cell><text:p>a</text:p></table:table-cell></table:table-row>"
    deep += "</table:table-row-group>" * 300
    write("deep.odt", odt(odt_content("<table:table>" + deep + "</table:table>")))

    nested = "<mc:AlternateContent><mc:Choice>" * 300 + "<w:t>a</w:t>"
    nested += "</mc:Choice></mc:AlternateContent>" * 300
    write("deep.docx", docx(docx_body("<w:p><w:r>" + nested + "</w:r></w:p>")))
    write("deep.rtf", b"{\\rtf1 " + (b"{" * 300) + b"a" + (b"}" * 300) + b"}")

    write("spaces.odt", odt(odt_content(
        '<text:p><text:s text:c="99999999"/></text:p>')))
    write("repeat-rows.odt", odt(odt_content(
        "<table:table><table:table-row table:number-rows-repeated=\"100000\">"
        "<table:table-cell><text:p>x</text:p></table:table-cell>"
        "</table:table-row></table:table>")))

    rows = b"\\trowd\\cell\\row" * 10001
    write("rows-10001.rtf", b"{\\rtf1 " + rows + b"}")

    # 2000 by 26 is 52000 cells, past the 50000 cap. The reader keeps the
    # first rows and the text in them.
    cell = "<w:tc><w:p><w:r><w:t>a</w:t></w:r></w:p></w:tc>"
    row = "<w:tr>" + cell * 26 + "</w:tr>"
    grid = "<w:tblGrid>" + "<w:gridCol w:w=\"500\"/>" * 26 + "</w:tblGrid>"
    write("table-2000x26.docx", docx(docx_body(
        "<w:tbl>" + grid + row * 2000 + "</w:tbl>")))

    paragraphs = "<w:p><w:r><w:t>x</w:t></w:r></w:p>" * 300
    write("toc-open.docx", docx(docx_body(
        '<w:p><w:r><w:fldChar w:fldCharType="begin"/>'
        '<w:instrText> TOC </w:instrText></w:r></w:p>' + paragraphs)))

    # magic R5DC, header size 16, version 3, data size 0xFFFFFFFF, big-endian.
    write("oversized.r5doc", bytes.fromhex("523544430000001000000003ffffffff"))


if __name__ == "__main__":
    main()
