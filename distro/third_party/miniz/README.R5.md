# miniz in R5

miniz, a small zlib and ZIP library, for the ODT and DOCX translators: an
OpenDocument file and a Word document are ZIP archives (`docs/WRITAN.md`).
The owner chose it on 2 Dec 2026.

| | |
|---|---|
| Project | miniz, https://github.com/richgel999/miniz |
| Version | 3.0.2, with the R5 change below |
| Archive | `miniz-3.0.2.zip` from the GitHub release, SHA-256 `ada38db0b703a56d3dd6d57bf84a9c5d664921d870d8fea4db153979fb5332c5` |
| License | MIT (`LICENSE`), Copyright 2013-2014 RAD Game Tools and Valve Software, Copyright 2010-2014 Rich Geldreich and Tenacious Software LLC |
| Built as | a static library (`libminiz.a`) linked into the ODT and DOCX translators only |

## What is here

`miniz.c` and `miniz.h` (the amalgamated release) and `LICENSE`. `miniz.h`
and `LICENSE` are unchanged. Added: this file and `Jamfile`.

## The R5 change in miniz.c (4 Dec 2026, #4864)

Word did not open the ODT files Writan wrote. Two details of the ZIP that
miniz writes differed from what Word accepts:

- **Version 20.** A stored (uncompressed) entry said "version needed to
  extract 0" in its local and central headers. An OpenDocument package
  must start with the stored `mimetype` entry, and Word refuses a package
  whose entries say version 0. Every entry now says 20, as a deflated one
  already did.
- **Sizes in the local header.** `mz_zip_writer_add_mem_ex_v2()` ignored
  the documented flag `MZ_ZIP_FLAG_WRITE_HEADER_SET_SIZE`: only the path
  that reads through a callback honoured it. Without it an entry has bit 3
  set, zeros in the local header and a data descriptor after the data.
  With the flag the call now leaves bit 3 off, writes no data descriptor,
  and rewrites the local header after compressing with the real CRC and
  sizes. The rewritten header has the same size as the first one, so no
  offset moves. Readers that look only at the local header, as Word does
  for the `mimetype` entry, see the real sizes.

The DOCX and ODT translators pass that flag together with
`MZ_ZIP_FLAG_ASCII_FILENAME`. No other program links `libminiz.a`, so
nothing else sees the change. Each changed place in `miniz.c` is marked with
an SPDX snippet (MIT, R5 Operating System Contributors).

An update replaces `miniz.c`, `miniz.h` and `LICENSE`, puts this change back
if the new release still needs it, and updates the version and checksum.
