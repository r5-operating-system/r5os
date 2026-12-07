<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# PDFium: licence report and build

The report `AGENTS.md` ("Licensing", "Before adding a component") asks for,
for the PDF translator of `docs/design/TRACKER-2027.md`, section 4 (owner
choice 7, issue #4903). The owner approved PDFium on 4 Dec 2026, and this
list, the build route and "brotli off" on 7 Dec 2026. The short entries are
in `docs/LICENSING.md`, `THIRD_PARTY_NOTICES.md` and About R5 › License
info; the recipe's changes are in `distro/pdfium/COMPAT.md`.

## What is built in

PDFium `chromium/8206`, commit `9469fd74d1` (4 Dec 2026), with its AGG
renderer. Found by following the `deps` of `core/` and `fpdfsdk/` in its
`BUILD.gn` files with these arguments (`distro/pdfium/build-pdfium.sh`):
`pdf_enable_xfa=false`, `pdf_enable_v8=false`, `pdf_use_skia=false`,
`pdf_use_partition_alloc=false`, `pdf_enable_fontations=false`, the Rust
codecs off, `pdf_enable_brotli=false`, `use_custom_libcxx=false`,
`is_component_build=false`.

| Component | Version | SPDX, as R5 uses it | Copyright | How |
|---|---|---|---|---|
| PDFium (core, fpdfsdk, the base-14 font data) | `chromium/8206` | BSD-3-Clause | "Copyright 2014 The PDFium Authors" (`LICENSE`, `AUTHORS`) | static, in the translator |
| Anti-Grain Geometry, PDFium's copy (`third_party/agg23`) | 2.3 | `LicenseRef-AGG-2.3`: its own permissive notice (PDFium's README calls it MIT; the text is not the MIT text) | "Copyright (C) 2002-2005 Maxim Shemanarev (McSeem)" | static, bundled |
| Little CMS, PDFium's copy (`third_party/lcms`) | 2.19.1 | MIT | "Copyright (c) 2023 Marti Maria Saguer" | static, bundled |
| OpenJPEG, PDFium's copy (`third_party/libopenjpeg`) | 2.5.4 | BSD-2-Clause | Université catholique de Louvain (UCL), Belgium, and the other OpenJPEG authors (2002-2014 and later) | static, bundled |
| Abseil | `56722f9eb6` (PDFium's `DEPS`) | Apache-2.0 | The Abseil Authors | static, bundled |
| Highway | `2607d3b5b0` (PDFium's `DEPS`) | Apache-2.0 (this revision ships only the Apache text) | Google LLC | static, bundled |
| libyuv (`pdf_use_libyuv` is always on) | `1e2e3a3599` | BSD-3-Clause, with its patent grant | The LibYuv Project Authors | static, bundled |
| fast_float | 8.3 | MIT (offered as MIT, Apache-2.0 or BSL-1.0) | The fast_float authors | header only |
| dragonbox | 1.1.3 | BSL-1.0 (offered as Apache-2.0 WITH LLVM-exception or BSL-1.0) | Junekey Jeon | header only |
| HarfBuzz (font subsetting in `fpdfapi/edit`) | 14.2.0, the release Writan uses (not PDFium's 15.1) | MIT-Modern-Variant | Google, Inc. and the other HarfBuzz authors | static, built from the release's single-file sources |
| ICU `icuuc` (character classes, bidi) | 74.1 | Unicode-3.0 | "Copyright © 2016-2023 Unicode, Inc." | system: Haiku's `icu74`, already in the image |
| FreeType | 2.14.3 | FTL (offered as FTL or GPL-2.0-or-later; FTL, as Haiku) | The FreeType Project | system: Haiku's `freetype`, already in the image |
| zlib | 1.3.2 | Zlib | Jean-loup Gailly, Mark Adler | system, already in the image |
| libpng | 1.6.53 | libpng-2.0 | Cosmin Truta and others | system, already in the image |
| libjpeg-turbo | 3.1.4.1 | IJG AND BSD-3-Clause AND Zlib | IJG, the libjpeg-turbo authors | system, already in the image |

Only at build time, not in the binary: Chromium's `//build` and
`//buildtools` (BSD-3-Clause, The Chromium Authors), gn (BSD-3-Clause, built
from source), ninja (Apache-2.0).

Not built: V8 and XFA (and with them `fxjs`, `fxbarcode`, `bigint`,
`libtiff`), PDFium's own Skia, partition_alloc, brotli (MIT, off for now:
brotli streams are rare in PDF; the licence would be fine), the Rust codecs
and Fontations, simdutf and googletest (tests only), cpu_features, FP16 and
llvm-libc (Skia or Android only), the Noto test fonts (OFL-1.1, tests only).

## Duties

- No copyleft part. No source offer is required.
- The notices: the texts in `LICENSES/` (PDFium, AGG, lcms2, OpenJPEG,
  Abseil, Highway, libyuv and its `PATENTS`, fast_float, BSL-1.0; HarfBuzz
  in `distro/third_party/harfbuzz/COPYING`), the section in
  `THIRD_PARTY_NOTICES.md`, the row in `docs/LICENSING.md`, and the entry
  on About R5 › License info. The package carries the same texts in
  `documentation/pdfium`.
- Apache-2.0 (Abseil, Highway): their `LICENSE`, unmodified; neither has a
  `NOTICE` file. R5 does not change them except
  `distro/pdfium/patches/abseil-haiku-gettid.patch`, listed in the notices.
- The BSD licences of PDFium, libyuv and OpenJPEG: the names of Google,
  Foxit and the contributors may not be used to endorse or promote R5.
- Combination: the translator is R5 code (MIT) and links a BSD-3 static
  library and Haiku's `libbe` and `libtranslation` (MIT). Nothing goes
  into `libbe`, a `libr5*` library or the kernel.

## Build

| Question | Choice |
|---|---|
| Recipe | R5's own, `distro/pdfium`, as `distro/skia`: `pins.sh` pins every commit, the source is fetched by hash and never stored in git |
| Build system | GN and ninja with PDFium's own `BUILD.gn` files and an R5 toolchain file; four small patches (`distro/pdfium/COMPAT.md`) |
| System or bundled | system: FreeType, ICU 74, zlib, libpng, libjpeg-turbo; bundled, static: AGG, lcms2, OpenJPEG, Abseil, Highway, libyuv, HarfBuzz 14.2.0, fast_float, dragonbox |
| Form | static `libpdfium.a` in `PDFTranslator` only. Build-only package `pdfium_devel-8206.0-1` (5.5 MB), a GitHub Release asset pinned in `distro/packages/packages.sha256`, role `pdfium`; never in the image |
| Size in the image | `PDFTranslator`: 3.6 MB (3,629,281 bytes; 3.2 MB stripped), measured on the image of 7 Dec 2026. The `pdfium_devel` build package is 5.6 MB and does not go into the image |
