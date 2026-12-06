# pugixml in R5

pugixml, a small XML parser, for the ODT and DOCX translators
(`docs/WRITAN.md`). The owner chose it on 2 Dec 2026.

| | |
|---|---|
| Project | pugixml, https://github.com/zeux/pugixml |
| Version | 1.15 |
| Archive | `pugixml-1.15.tar.gz` from the GitHub release, SHA-256 `655ade57fa703fb421c2eb9a0113b5064bddb145d415dd1f88c79353d90d511a` |
| License | MIT (`LICENSE.md`), Copyright (c) 2006-2025 Arseny Kapoulkine |
| Built as | a static library (`libpugixml.a`) linked into the ODT and DOCX translators |

## What is here

`pugixml.cpp`, `pugixml.hpp` and `pugiconfig.hpp` from the `src/` folder of the
archive, with `LICENSE.md`. Added: this file and `Jamfile`. An
update replaces those three files and updates the version and checksum.

One change, in `pugiconfig.hpp` (marked with SPDX snippet tags, MIT):
`PUGIXML_NO_XPATH` and `PUGIXML_NO_EXCEPTIONS` are defined (Writan review
6.3). XPath is the only part that throws; the translators walk the tree
themselves. An update must define both again.
