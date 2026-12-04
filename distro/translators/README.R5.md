# Text translators in R5

| Folder | Built at | Origin |
|---|---|---|
| `stxt` | `src/add-ons/translators/stxt` | Haiku's plain text translator (MIT), with R5 changes |
| `rtf` | `src/add-ons/translators/rtf` | Haiku's RTF translator (MIT), with R5 changes |
| `odt` | `src/add-ons/translators/odt` | R5 (MIT), written from OASIS ODF 1.3 |
| `r5document` | `src/add-ons/translators/r5document` | R5 (MIT): `DocumentText.cpp`, compiled into all three |

`scripts/apply-writan.py` copies them into the tree (Writan round 1,
`docs/WRITAN.md`).

All three read and write the base format of the Document Kit (`R5DC`,
`application/x-vnd.R5-document`, `docs/LIBR5.md`). That is how Writan opens
and saves files: only through `BTranslatorRoster`.

- Plain text: R5DC to plain text and Be styled text, and both into R5DC
  (through styled text, so the character set is found as before).
- RTF: every conversion goes through a document now. RTF is read with `\u`
  text, code page 1252, paragraph formats, highlight, the paper and the
  `\info` title and author, and written with `\u` instead of raw UTF-8.
  Haiku's `convert.cpp` is no longer built and was removed. A fix in
  `RTF.cpp`: the minus of a negative number was lost.
- ODT: OpenDocument text to and from R5DC, on pugixml and miniz
  (`distro/third_party`). Lists and tables are read as plain paragraphs
  until a later round has them.

The R5 changes in Haiku files are marked with `SPDX-Snippet` tags.
