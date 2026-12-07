<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# PDFium on R5: what the recipe changes, and why

Each row is a step of `build-pdfium.sh` with `x86_64-unknown-haiku-gcc`
13.3.0 that needed an R5 file or patch, and the fix. Order: `fetch-pdfium.sh`,
`build-pdfium.sh`, `pack-pdfium.sh`, then `scripts/publish-package.sh
<hpkg> pdfium`. Every patch is applied only once (`git apply --check`) and
named after the tree it changes: `build-*` Chromium's `//build`, `abseil-*`
Abseil, `pdfium-*` PDFium.

| Where | Problem | Fix |
|---|---|---|
| gn | Skia's gn (`b2afae12`) cannot read PDFium's `.gn` ("Assignment had no effect", `expand_directory_allowlist`) | `fetch-pdfium.sh` builds the gn that PDFium's `DEPS` names (`gn_version`), from source with the host g++ and `--allow-warnings` |
| `.gn` | `script_executable` points to `//third_party/cpython3`, which R5 does not fetch | `gn gen --script-executable=python3` |
| `//build/config/gclient_args.gni` | gclient writes it; R5 fetches without gclient | `gn/gclient_args.gni` |
| root `BUILD.gn` | names test targets (`//third_party/test_fonts`, `//third_party/simdutf`) that R5 does not fetch | empty targets written by `build-pdfium.sh` (`stub`); `--root-target=//:pdfium` builds only the library |
| toolchain | Chromium has no Haiku toolchain | `gn/toolchain/BUILD.gn` (`//build/toolchain/r5:x64`): Chromium's `gcc_toolchain` with Haiku's cross-tools, `target_os="linux"` |
| ICU | Chromium's ICU is 300 MB and the image has ICU 74 | `gn/icu/BUILD.gn`: the build package's headers, `USE_SYSTEM_ICUUC`; the translator links `libicuuc.so` |
| FreeType | Chromium's system FreeType goes through pkg-config, which WSL lacks for Haiku | `build-pdfium.sh` writes a small `pkg-config` that answers for `freetype2` from the build package; `use_system_freetype=true`, the translator links `libfreetype.so` |
| `ft_adobe_glyph_list` undefined at the translator link | A GN stub for FreeType (first try) skipped PDFium's `DEFINE_PS_TABLES_DATA`, which only the system-FreeType path sets | Replaced by the pkg-config helper above; the stub is gone |
| libjpeg-turbo | `core/fxcodec` asks for `//third_party/libjpeg_turbo:libjpeg_headers` even with `use_system_libjpeg` | `gn/libjpeg_turbo/BUILD.gn`: empty targets; headers through `CPATH`, the translator links `libjpeg.so` |
| zlib, libpng | — | PDFium's own `use_system_zlib` and `use_system_libpng`; headers through `CPATH` |
| HarfBuzz | PDFium's `DEPS` names HarfBuzz 15.1; R5 already ships 14.2.0 for Writan | `pins.sh` fetches the 14.2.0 release; `gn/harfbuzz/BUILD.gn` builds its single-file `harfbuzz.cc` and `harfbuzz-subset.cc` with PDFium's own defines |
| `build/build_config.h` | `#error Please add support for your platform` (no `__HAIKU__`) | `build-haiku-is-linux.patch`: `__HAIKU__` defines `OS_LINUX`, matching GN's `target_os="linux"` |
| `build/config/compiler/BUILD.gn` | `-std=c23` is unknown to GCC 13 | `build-gcc13-c2x.patch`: `-std=c2x` for GCC |
| `core/fxcrt/fx_memory_wrappers.h` | Haiku's libstdc++ uses the copy-on-write `std::string`, which compares allocators through a `const` reference; `FxPartitionAllocAllocator::operator==` was not `const` | `pdfium-allocator-compare-const.patch` makes `==` and `!=` `const` |
| Abseil `sysinfo.cc` | `GetTID()` falls back to `static_cast<pid_t>(pthread_self())`; on Haiku `pthread_t` is a pointer | `abseil-haiku-gettid.patch`: `find_thread(nullptr)` |
| the shared Haiku tree | the cross compiler reads the tree's sysroot, which a jam in another session rewrites (seen: `stdint.h: No such file` in 85 files) | `build-pdfium.sh` holds `scripts/build-lock.sh` for `gn gen` and ninja |
