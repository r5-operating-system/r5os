#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Writes doc.odt, a small OpenDocument text with one paragraph, into OUTDIR,
for scripts/tracker-icons-guest.sh. It has no Thumbnails/thumbnail.png, as a
file Writan saves, so the only preview Tracker can show is the one in its
Media:Thumbnail attribute.

    make-icons-test.py OUTDIR
"""

import os
import sys
import zipfile

MANIFEST = """<?xml version="1.0" encoding="UTF-8"?>
<manifest:manifest xmlns:manifest="urn:oasis:names:tc:opendocument:xmlns:manifest:1.0" manifest:version="1.2">
 <manifest:file-entry manifest:full-path="/" manifest:media-type="application/vnd.oasis.opendocument.text"/>
 <manifest:file-entry manifest:full-path="content.xml" manifest:media-type="text/xml"/>
</manifest:manifest>
"""

CONTENT = """<?xml version="1.0" encoding="UTF-8"?>
<office:document-content xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" office:version="1.2">
 <office:body>
  <office:text>
   <text:p>A document for the Tracker icon test.</text:p>
  </office:text>
 </office:body>
</office:document-content>
"""


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    path = os.path.join(sys.argv[1], "doc.odt")
    with zipfile.ZipFile(path, "w") as archive:
        # "mimetype" first and stored, as the format asks
        archive.writestr(zipfile.ZipInfo("mimetype"),
                         "application/vnd.oasis.opendocument.text",
                         compress_type=zipfile.ZIP_STORED)
        archive.writestr("META-INF/manifest.xml", MANIFEST,
                         compress_type=zipfile.ZIP_DEFLATED)
        archive.writestr("content.xml", CONTENT,
                         compress_type=zipfile.ZIP_DEFLATED)
    print(path)


if __name__ == "__main__":
    main()
