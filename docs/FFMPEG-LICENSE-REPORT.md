<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# FFmpeg 8.1: licence report and inventory

For step A1 of `docs/design/VIDEO-DECODE.md` ([#6265](https://github.com/r5-operating-system/r5os/issues/6265)): R5's own FFmpeg 8.1.4 for the Media Kit plugin, with Vulkan and without GPL or "nonfree" parts. The owner chose an own FFmpeg on 27 Dec 2026. The list was approved the same day. The recipe is `distro/ffmpeg`, and `docs/FFMPEG.md` describes the result.

## Proposal in short

1. FFmpeg becomes **LGPL-2.1-or-later**. Today's `ffmpeg6` is LGPL-3.0-or-later, only because it is built with GMP.
2. Only the libraries that the plugin can reach: 11 instead of 26. Nothing that plays or can be saved through the Media Kit today is lost by this list.
3. The libraries have names of their own (`libavcodec_r5.so.62`) and are in the package of the plugin, `haiku_datatranslators`. The recipe makes them as `r5_ffmpeg`, an input of the build. It then never collides with the `ffmpeg6` and `ffmpeg8` packages of HaikuPorts, and an update from there cannot replace it by one without Vulkan.

## Licences

Licences were read in the source of the version named, or in the package that R5 already uses where that is said. All libraries are linked shared.

### In the proposal

| Component | Version | SPDX | Copyright | What it is for |
|---|---|---|---|---|
| FFmpeg: avcodec, avformat, avutil, avfilter, swscale, swresample | 8.1.4 | LGPL-2.1-or-later. Without `--enable-gpl`, `--enable-version3` and `--enable-nonfree`; FFmpeg then leaves its GPL files out itself. Some files are MIT, BSD or IJG (`LICENSE.md`) | Fabrice Bellard and the FFmpeg developers | |
| dav1d | 1.5.4 | BSD-2-Clause (package) | VideoLAN and dav1d authors | AV1 on the processor |
| libtheora, with libogg | 1.1.1, 1.3.6 | BSD-3-Clause (packages) | Xiph.Org Foundation | Saving as Theora, which the plugin offers. FFmpeg has no Theora encoder of its own |
| libopenmpt | 0.8.3 | BSD-3-Clause (package) | OpenMPT project | Module music (MOD, XM, IT) |
| game_music_emu | 0.6.5 | LGPL-2.1-or-later | Shay Green and others | Game music (NSF, SPC, VGM). It can be built with a GPL-2.0-or-later part (MAME). The package was not: its library contains `Ym2612_Nuked`, the LGPL one |
| OpenSSL | 3.5.10 | Apache-2.0 | The OpenSSL Project | Streams whose parts come over HTTPS |
| libxml2 | 2.15.3 | MIT (package) | Daniel Veillard and others | DASH streams |
| zlib | 1.3.2 | Zlib (package) | Jean-loup Gailly, Mark Adler | Matroska and others |
| bzip2 | 1.0.8 | bzip2-1.0.6 (package) | Julian Seward | Matroska |
| liblzma (xz) | 5.8.3 | 0BSD. The GPL and LGPL parts of xz are other programs, not this library | Lasse Collin and others | TIFF |
| libiconv | 1.18 | LGPL-2.1-or-later. The program `iconv` is GPL, not this library | Free Software Foundation | Names and subtitles in other character sets |
| Vulkan-Loader | 1.4.367 | Apache-2.0 (package: and MIT) | The Khronos Group and others | Opened at run time, not linked. Without it FFmpeg uses the processor |
| Vulkan-Headers | 1.4.317 or later | Apache-2.0 OR MIT | The Khronos Group | Only to build |

At build time only: NASM (BSD-2-Clause) and the cross compiler.

### Left out

| Component | SPDX | Why |
|---|---|---|
| fdk-aac | `LicenseRef-Fraunhofer-FDK-AAC` | FFmpeg has it in its list "nonfree", and its text gives no patent licence. The plugin never used it: it asks for AAC by its number, and FFmpeg's own decoder and encoder come first in the list (`libavcodec/allcodecs.c`) |
| GMP | LGPL-3.0-or-later OR GPL-2.0-or-later | Only for the old RTMPE streams, which can use OpenSSL. It is what makes FFmpeg LGPL 3 |
| LAME | LGPL-2.0-or-later | Only to save MP3. The plugin does not offer that, today either |
| FriBidi, libass, FreeType, Fontconfig | LGPL-2.1-or-later, ISC, FTL, MIT-like | Only for filters that draw text. The plugin uses one filter, `yadif` |
| SoX Resampler | LGPL-2.1-or-later | Only when a program asks for it by name |
| Opus, Speex, Vorbis, libvpx, WebP, OpenJPEG, Snappy | BSD | FFmpeg's own decoders come first. These libraries only add encoders that the plugin does not offer |
| LADSPA | LGPL-2.1-or-later | A filter for sound plug-ins, not used |

Seven packages are then needed by nothing else in the build: `fdk_aac`, `lame`, `soxr`, `snappy`, `speex`, `libvpx1.16` and `opus`. Of the packages in the build tree, only `ffmpeg6` asks for them, and no file in the others names their libraries. The Godot packages and 23 small apps of the store were not there to check; they are not on the image. Two other libraries did come to the image only through `ffmpeg6` and are used by something else: `libvorbisfile` (Haiku's `libmidi` links it) and `libharfbuzz` (FreeType opens it by itself). The `haiku` package now asks for both.

### Files under the GPL in an "LGPL" build

FFmpeg's `configure` calls a build LGPL when no switch for the GPL is on. It does not look at the files. In 8.1.4 two filters without such a switch use files whose header says GPL-2.0-or-later: `perlin` uses `libavfilter/perlin.c`, and `codecview` uses `libavfilter/qp_table.c` and `qp_table.h`. FFmpeg's `LICENSE.md` does not name them. The first R5 build had both in it; it was never published. The recipe now leaves the two filters out, which the plugin does not use, and `distro/ffmpeg/notices.py` reads the header of every compiled file and stops at one under the GPL.

One file names the GPL and stays: `libavcodec/truemotion1data.h`, the tables of the old TrueMotion 1 format. Its header says that the data was part of On2's VpVision, which is under the GPL, and that it is "redistributed with libavcodec under the GNU LGPL using the common understanding that data tables necessary for decoding algorithms are not necessarily copyrightable". The file itself has the LGPL header. Leaving the decoder out would lose a format that plays today.

## Duties

- **LGPL.** The libraries are shared and can be replaced. R5 offers the source: the release archive of FFmpeg (pinned by sha256), our patches, and the exact `configure` line. Archive and patches go next to `r5_ffmpeg` on its release page, so the source does not depend on another site. The text is in `LICENSES/LGPL-2.1.txt`.
- **Notices.** A row in `docs/LICENSING.md`, a part in `THIRD_PARTY_NOTICES.md`, an entry on the License info page, the credit in About R5, and the texts in `haiku_datatranslators` (`/boot/system/documentation/packages/r5_ffmpeg`): the LGPL, and every notice of the compiled files that have a licence of their own. The Independent JPEG Group asks for its credit in the documentation; it is in all of them.
- **Combination.** Only the add-on `ffmpeg` (MIT) links these libraries. Nothing goes in `libbe`, `libmedia`, a `libr5*` library or the kernel. GPL and other programs keep the HaikuPorts packages.
- **Patents.** An LGPL licence does not cover patents on formats. R5 already ships the H.264, H.265 and AAC decoders of FFmpeg; this list adds no format.

## Inventory: what uses FFmpeg

Searched on 27 Dec 2026 in this repository, in every package of the build, and in the HaikuPorts list for x86_64.

### In R5

| Place | Uses | What happens |
|---|---|---|
| `haiku/src/add-ons/media/plugins/ffmpeg` | All six libraries. **The only program in R5 that links them.** MediaPlayer, the media server and every other program get there through the Media Kit | Copied to `distro/`, ported to 8.1. Found so far: `avcodec_close()` is gone (two uses in `AVCodecEncoder.cpp`), `AVFrame::key_frame` is gone (`gfx_util.cpp:297`), `AVCodec::sample_fmts` still works but is marked as old (`AVFormatWriter.cpp`) |
| `BuildFeatures` (`distro/rest/build/jam`) | Finds `ffmpeg6` and `ffmpeg6_devel` | Finds `r5_ffmpeg` and `r5_ffmpeg_devel`. The feature stays `ffmpeg` |
| `haiku_datatranslators` (`distro/rest/src/data/package_infos/generic`) | Asks for `lib:libavcodec >= 60` and four more | Has the six libraries in it, and asks for the ten libraries that they are linked with |
| Package list `HaikuPorts/x86_64` | `ffmpeg6-6.1.5-2`, `ffmpeg6_devel-6.1.5-2` | Both lines stay in the list, for the way back. The build does not use them while `r5_ffmpeg_devel` is there, and nothing brings `ffmpeg6` to the image |
| About R5 (`distro/rest/src/apps/aboutsystem/AboutContent.cpp`) | The credit | Year, holders and licence corrected |
| `ArchitectureRules`, image list `regular` | The folder of the plugin | No change |
| `r5servo` and the other R5 packages | None asks for FFmpeg | No change |

### Programs from HaikuPorts that a person can install

| FFmpeg | Programs | What happens |
|---|---|---|
| `ffmpeg6` (avcodec 60) | 37 packages, among them VLC, Audacity, Blender 3, MPlayer, RetroArch, Qt 6 Multimedia and OpenCV | `ffmpeg6` is no longer on the image, so it is installed together with the program |
| `ffmpeg8` (avcodec 62) | 14 packages, among them mpv, Mixxx, Telegram Desktop, digiKam and OpenMW | As today: `ffmpeg8` comes with the program |
| `ffmpeg` 4 (avcodec 58) | 5 packages, among them HandBrake | As today |
| The command `ffmpeg` | 5 packages, and `yt_dlp` and `youtube_dl` | As today: from the `_tools` packages. We make no command |

## Why own library names

HaikuPorts has `ffmpeg8-8.1.4-1` with files of the same names that ours would have. Two active packages cannot both own `/system/lib/libavcodec.so.62`.

| Way | Good | Bad |
|---|---|---|
| **Own names (proposal):** `--build-suffix=_r5`, and version names of our own in the libraries | Never a collision. An update of `ffmpeg8` cannot change how R5 plays video. Our list can stay short | Someone who installs a program with `ffmpeg8` has FFmpeg twice, about 25 MB unpacked for today's version |
| Our own `ffmpeg8` in place of theirs | One copy | Ours must then have everything that those 14 programs need, fdk-aac included. The next `ffmpeg8` from HaikuPorts replaces ours, and video goes back to the processor without a word |

The version names inside the libraries (`LIBAVCODEC_62`) get an R5 name too. A program that uses `ffmpeg8` itself and also plays through the Media Kit then has both in one process, and each finds its own functions. `distro/ffmpeg/test` has the test program for that.

**Way back.** The plugin keeps building with `ffmpeg6`: `BuildFeatures` takes the R5 package when it is there and `ffmpeg6` otherwise. Going back is taking the two `r5_ffmpeg` lines out of the package list, not another change of the code. The `ffmpeg6` lines are still there; without either `_devel` package the plugin drops out of the image.

## What still has to be shown

- That the test program with two FFmpegs in one process passes on R5.
- That an update from Alpha 1 brings the new plugin with its libraries. The way through the code is in `docs/FFMPEG.md`, "Where the libraries are".
- That every format plays as before. That needs R5 itself, so the build and test of the lead.
