# libharu in R5

libharu 2.4.6, the free PDF library, for Save as PDF (PDF Writer,
`distro/print/pdfwriter`, `docs/PRINTERS.md`). The owner chose on 30 Nov 2026
to keep its source here rather than as a package.

| | |
|---|---|
| Project | libharu, https://github.com/libharu/libharu |
| Version | 2.4.6 (tag v2.4.6, 26 Mar 2026, with the security fixes of #362) |
| Archive | `libharu-2.4.6.tar.gz` from the GitHub tag, SHA-256 `dce4a88dbd34a902c4f485b7a34f7eb2127ee6613b102e798e34d2f0363d3b4b` |
| License | Zlib (`LICENSE`), Copyright (C) 1999-2006 Takeshi Kanno, (C) 2007-2009 Antony Dovgal |
| Built as | a static library linked into the PDF Writer add-on |

## What is here

`src/` and `include/` from the archive, unchanged, except:

- left out: the Chinese, Japanese and Korean predefined fonts and encodings
  (`hpdf_fontdef_cns.c`, `hpdf_fontdef_cnt.c`, `hpdf_fontdef_jp.c`,
  `hpdf_fontdef_kr.c`, `hpdf_encoder_cns.c`, `hpdf_encoder_cnt.c`,
  `hpdf_encoder_jp.c`, `hpdf_encoder_kr.c`, 1.2 MB). PDF Writer embeds the
  TrueType font a program used, with UTF-8, which covers every script;
- added: `include/hpdf_config.h` (what CMake writes: zlib and libpng on),
  this file and `Jamfile`.

The CMake files, demos, bindings and documentation of the archive are not
copied. An update replaces `src/` and `include/` from a new release, checks
this list, and updates the version and checksum above.
