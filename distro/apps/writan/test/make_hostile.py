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

    write_review_samples()
    write_round8_samples()


# The code review of 4 Dec 2026, translators C1-C8: one file per finding.

PICTURE = (
    '<w:p><w:r><w:drawing><wp:inline><wp:extent cx="914400" cy="914400"/>'
    '<wp:docPr id="1" name="p"/><a:graphic><a:graphicData'
    ' uri="http://schemas.openxmlformats.org/drawingml/2006/picture">'
    '<pic:pic><pic:blipFill><a:blip r:embed="rIdImage"/></pic:blipFill>'
    "</pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing>"
    "</w:r></w:p>"
)


def docx_full(body, parts, relationships, types=""):
    document = (
        '<?xml version="1.0" encoding="UTF-8"?>'
        '<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"'
        ' xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"'
        ' xmlns:wp="http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing"'
        ' xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main"'
        ' xmlns:pic="http://schemas.openxmlformats.org/drawingml/2006/picture">'
        "<w:body>" + body + "</w:body></w:document>"
    ).encode("utf-8")
    rels = (
        '<?xml version="1.0" encoding="UTF-8"?>'
        '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
        + relationships + "</Relationships>"
    ).encode("utf-8")
    content_types = DOCX_TYPES[1].replace(
        b"</Types>", types.encode("utf-8") + b"</Types>")
    return zip_bytes([("[Content_Types].xml", content_types), DOCX_RELS,
        ("word/document.xml", document),
        ("word/_rels/document.xml.rels", rels)] + parts)


def image_relationship(target):
    return ('<Relationship Id="rIdImage" Type="http://schemas.openxmlformats.org/'
        'officeDocument/2006/relationships/image" Target="' + target + '"/>')


def write_review_samples():
    # C1: one 60 MB image of zeros, pictured 200 times. Unpacked once per
    # picture that is 12 GB; the budget has to count every unpack.
    zeros = b"\0" * (60 * 1024 * 1024)
    write("dupe-image.docx", docx_full(PICTURE * 200,
        [("word/media/zero.png", zeros)], image_relationship("media/zero.png"),
        '<Default Extension="png" ContentType="image/png"/>'))

    # C2: a picture part named document.xml, 120 MB of zeros. Named like
    # the main part, it was allowed the main part's cap without counting.
    big = b"\0" * (120 * 1024 * 1024)
    write("fake-main.docx", docx_full(PICTURE * 4,
        [("word/media/document.xml", big)],
        image_relationship("media/document.xml")))

    # C3: a styled-text stream whose STYL block claims a million runs and
    # holds one (12-byte header, 148 bytes per run).
    import struct
    text = b"Hello"
    runs = struct.pack(">4sii", b"Ali!", 0, 1000000) + b"\0" * 148
    stream = struct.pack(">4siii", b"STXT", 16, 0, 100)
    stream += struct.pack(">4siii", b"TEXT", 16, len(text), 0) + text
    stream += struct.pack(">4siiii", b"STYL", 20, len(runs), 0, len(text))
    write("styl-count.stxt", stream + runs)

    # C4: U+1F600 as a \u pair, then a lone high and a lone low half.
    write("surrogates.rtf",
        b"{\\rtf1\\uc1 a\\u-10179?\\u-8704?b\\u-10179?c\\u-8704?d}")

    # C5, C6: control characters in the text and in the document title,
    # which the DOCX and ODT writers have to leave out of their XML.
    write("control.rtf",
        b"{\\rtf1{\\info{\\title t\\'01\\'02itle}{\\author a\\'1fb}}"
        b"x\\'01y\\'08z\\'1b\\u1?\\u31?end}")

    # C7: lengths that are infinite, huge, zero or negative.
    write("lengths.docx", docx_full(
        '<w:p><w:pPr><w:ind w:left="99999999999" w:right="-2147483648"'
        ' w:hanging="1e40"/><w:spacing w:before="-5" w:after="inf"/></w:pPr>'
        '<w:r><w:rPr><w:sz w:val="99999999"/></w:rPr><w:t>x</w:t></w:r></w:p>'
        + PICTURE.replace('cx="914400" cy="914400"',
            'cx="99999999999999" cy="-1"')
        + '<w:sectPr><w:pgSz w:w="0" w:h="99999999999"/><w:pgMar w:top="-1"'
        ' w:bottom="1e40" w:left="inf" w:right="nan"/><w:cols w:num="99999"'
        ' w:space="-1"/></w:sectPr>', [], ""))
    write("lengths.odt", zip_bytes([ODT_MANIFEST, ("content.xml",
        b'<?xml version="1.0" encoding="UTF-8"?>'
        b'<office:document-content'
        b' xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"'
        b' xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"'
        b' xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0"'
        b' xmlns:fo="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0"'
        b' office:version="1.3"><office:automatic-styles>'
        b'<style:style style:name="P1" style:family="paragraph">'
        b'<style:paragraph-properties fo:margin-left="1e40cm"'
        b' fo:margin-right="-inf" fo:text-indent="nanin" fo:margin-top="-3pt"/>'
        b'<style:text-properties fo:font-size="99999999pt"/></style:style>'
        b'</office:automatic-styles><office:body><office:text>'
        b'<text:p text:style-name="P1">x</text:p>'
        b'</office:text></office:body></office:document-content>')], ODT_MIME))

    # C8: 5000 sections that all use one header.
    header = (
        '<?xml version="1.0" encoding="UTF-8"?>'
        '<w:hdr xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">'
        + "<w:p><w:r><w:t>header</w:t></w:r></w:p>" * 50 + "</w:hdr>"
    ).encode("utf-8")
    section = ('<w:p><w:pPr><w:sectPr><w:headerReference w:type="default"'
        ' r:id="rIdHeader"/></w:sectPr></w:pPr><w:r><w:t>s</w:t></w:r></w:p>')
    write("sections.docx", docx_full(section * 5000,
        [("word/header1.xml", header)],
        '<Relationship Id="rIdHeader" Type="http://schemas.openxmlformats.org/'
        'officeDocument/2006/relationships/header" Target="header1.xml"/>'))
    styles = (
        b'<?xml version="1.0" encoding="UTF-8"?>'
        b'<office:document-styles'
        b' xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"'
        b' xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"'
        b' xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0"'
        b' office:version="1.3"><office:master-styles>'
        b'<style:master-page style:name="MP"><style:header>'
        + b"<text:p>header</text:p>" * 50 +
        b'</style:header></style:master-page></office:master-styles>'
        b'</office:document-styles>')
    content = (
        b'<?xml version="1.0" encoding="UTF-8"?>'
        b'<office:document-content'
        b' xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"'
        b' xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"'
        b' xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0"'
        b' office:version="1.3"><office:automatic-styles>'
        b'<style:style style:name="P1" style:family="paragraph"'
        b' style:master-page-name="MP"/></office:automatic-styles>'
        b'<office:body><office:text>'
        + b'<text:p text:style-name="P1">s</text:p>' * 5000 +
        b'</office:text></office:body></office:document-content>')
    write("sections.odt", zip_bytes([ODT_MANIFEST, ("content.xml", content),
        ("styles.xml", styles)], ODT_MIME))


# Review #4933 (round 8): one file per hostile reader finding.

ODT_ALL = (
    ' xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0"'
    ' xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0"'
    ' xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0"'
    ' xmlns:dc="http://purl.org/dc/elements/1.1/"'
    ' office:version="1.3"'
)


def odt_text(body):
    return ('<?xml version="1.0" encoding="UTF-8"?><office:document-content'
        + ODT_ALL + "><office:body><office:text>" + body
        + "</office:text></office:body></office:document-content>").encode("utf-8")


def write_round8_samples():
    # 2.1: the thumbnail of a DOCX is another DOCX, the thumbnail of an ODT
    # another ODT. Handing those to the translators again recursed.
    inner_docx = docx(docx_body("<w:p><w:r><w:t>inner</w:t></w:r></w:p>"))
    write("thumbnail-nested.docx", zip_bytes([DOCX_TYPES, DOCX_RELS,
        ("word/document.xml", docx_body("<w:p><w:r><w:t>x</w:t></w:r></w:p>")),
        ("docProps/thumbnail.jpeg", inner_docx)]))
    inner_odt = odt(odt_content("<text:p>inner</text:p>"))
    write("thumbnail-nested.odt", zip_bytes([ODT_MANIFEST,
        ("content.xml", odt_content("<text:p>x</text:p>")),
        ("Thumbnails/thumbnail.png", inner_odt)], ODT_MIME))

    # 2.3: a deletion that refers to itself twice: without a visited set
    # that is 2^25 expansions.
    write("change-loop.odt", odt(odt_text(
        '<text:tracked-changes><text:changed-region text:id="c1">'
        "<text:deletion><text:p>"
        '<text:change text:change-id="c1"/><text:change text:change-id="c1"/>'
        "</text:p></text:deletion></text:changed-region></text:tracked-changes>"
        '<text:p>a<text:change text:change-id="c1"/>b</text:p>')))

    # 2.2 and 2.19: 20000 nested elements inside mc:Choice, and inside an
    # ODT comment. Past kMaxNestingDepth the readers stop walking.
    nested = "<w:x>" * 20000 + "</w:x>" * 20000
    write("deep-choice.docx", docx(docx_body(
        "<w:p><w:r><mc:AlternateContent><mc:Choice>" + nested
        + "</mc:Choice><mc:Fallback><w:t>a</w:t></mc:Fallback>"
        "</mc:AlternateContent></w:r></w:p>")))
    span = "<text:span>" * 20000 + "a" + "</text:span>" * 20000
    write("deep-annotation.odt", odt(odt_text(
        "<text:p>x<office:annotation><text:p>" + span
        + "</text:p></office:annotation>y</text:p>")))

    # 2.4: two billion spaces asked for inside a comment.
    write("huge-space.odt", odt(odt_text(
        '<text:p>x<office:annotation><text:p><text:s text:c="2147483647"/>'
        "</text:p></office:annotation>y</text:p>")))

    # 2.5: 2000 repeated header rows of 64 cells: more than kMaxTableCells,
    # so the rows are cut and the header row count must be cut with them.
    write("header-rows.odt", odt(odt_text(
        "<table:table><table:table-column table:number-columns-repeated=\"64\"/>"
        "<table:table-header-rows>"
        '<table:table-row table:number-rows-repeated="2000">'
        '<table:table-cell table:number-columns-repeated="64"><text:p>h</text:p>'
        "</table:table-cell></table:table-row></table:table-header-rows>"
        "<table:table-row><table:table-cell><text:p>b</text:p></table:table-cell>"
        "</table:table-row></table:table>")))

    # Round 8 equations: 20000 nested fractions (past kMaxDepth), and a
    # matrix of 1100 rows of 66 cells (past kMaxMatrixRows and
    # kMaxMatrixColumns, under kMaxElements, so it is read and cut, not
    # kept as text). The reader cuts both; the layout stays within
    # kMaxLayoutNodes.
    def omml(math):
        return (
            '<?xml version="1.0" encoding="UTF-8"?>'
            '<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"'
            ' xmlns:m="http://schemas.openxmlformats.org/officeDocument/2006/math">'
            "<w:body><w:p><w:r><w:t>x</w:t></w:r><m:oMath>" + math
            + "</m:oMath></w:p></w:body></w:document>").encode("utf-8")
    fraction = ("<m:f><m:num><m:r><m:t>1</m:t></m:r></m:num><m:den>" * 20000
        + "<m:r><m:t>2</m:t></m:r>" + "</m:den></m:f>" * 20000)
    write("equation-deep.docx", docx(omml(fraction)))
    # Every node counts against kMaxElements, text nodes too, so only
    # the first cell of a row holds text.
    row = ("<m:mr><m:e><m:r><m:t>a</m:t></m:r></m:e>" + "<m:e/>" * 65
        + "</m:mr>")
    write("equation-matrix.docx", docx(omml("<m:m>" + row * 1100 + "</m:m>")))
    # A plain one for the screenshot: the quadratic formula.
    write("equation.docx", docx(omml(
        "<m:r><m:t>x=</m:t></m:r><m:f><m:num><m:r><m:t>-b\u00b1</m:t></m:r>"
        "<m:rad><m:radPr><m:degHide m:val=\"1\"/></m:radPr><m:deg/><m:e>"
        "<m:sSup><m:e><m:r><m:t>b</m:t></m:r></m:e><m:sup><m:r><m:t>2</m:t>"
        "</m:r></m:sup></m:sSup><m:r><m:t>-4ac</m:t></m:r></m:e></m:rad>"
        "</m:num><m:den><m:r><m:t>2a</m:t></m:r></m:den></m:f>")))


if __name__ == "__main__":
    main()
