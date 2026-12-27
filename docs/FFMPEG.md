<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# R5's own FFmpeg

The Media Kit plays and saves most sound and video through one add-on, `ffmpeg`, that links FFmpeg. R5 builds that FFmpeg itself, because HaikuPorts' builds have no Vulkan, and Vulkan is how the graphics card is to decode video (`docs/design/VIDEO-DECODE.md`). The licences are in `docs/FFMPEG-LICENSE-REPORT.md`.

| What | Where |
|---|---|
| Version, sha256 and the packages it is built with | `distro/ffmpeg/pins.sh` |
| The build, in WSL | `distro/ffmpeg/build-ffmpeg.sh` |
| Our one patch: own names for the symbol versions | `distro/ffmpeg/patches/` |
| The add-on's files that differ from Haiku's | `distro/media/src/add-ons/media/plugins/ffmpeg/` |
| What a build can do, and the difference with another one | `scripts/ffmpeg-formats.py` |
| Test with two FFmpegs in one process | `distro/ffmpeg/test/` |

## Names of our own

The libraries are called `libavcodec_r5.so.62` and so on, and their symbol versions `LIBAVCODEC_R5_62`. HaikuPorts' `ffmpeg8` has the same FFmpeg version, so without this the two could not be installed together. A program that is linked with `ffmpeg8` and plays a sound has both in one process. R5's `runtime_loader` compares the version name of a symbol, so each library finds its own side. `distro/ffmpeg/test/build.sh` builds a program that shows it.

## Formats

`scripts/ffmpeg-formats.py <lib folder> [<lib folder>]` reads the lists from the libraries themselves. Compared with HaikuPorts' `ffmpeg6-6.1.5-2`:

| List | ffmpeg6 | R5 | Gone | Can the add-on reach it? |
|---|---|---|---|---|
| Decoders | 501 | 503 | `libfdk_aac`, `libopus`, `libspeex`, `libvorbis`, `libvpx`, `libvpx-vp9` | No. It asks for a decoder by codec number, and FFmpeg gave its own decoder for all of these before, too |
| | | | `ayuv` | The files still play: FFmpeg 8 reads `AYUV` as raw video (`libavformat/riff.c`) |
| Encoders | 190 | 177 | `ayuv`, `hap`, `libfdk_aac`, `libmp3lame`, `libopenjpeg`, `libopus`, `libspeex`, `libvorbis`, `libvpx`, `libvpx-vp9`, `libwebp`, `libwebp_anim`, `sonic`, `sonicls` | No. It can save MPEG-4, MPEG-1, MPEG-2, Theora, DV, MJPEG, FLAC, AAC, AC-3 and raw audio (`EncoderTable.cpp`), and each gets the same encoder as before |
| Parsers | 81 | 89 | none | |
| Demuxers | 354 | 362 | none | |
| Muxers | 176 | 182 | `fifo_test` | No, a test of FFmpeg itself |
| Protocols | 40 | 40 | `hls` | No. FFmpeg 8 removed this old handler. HLS streams use the `hls` demuxer, which is there |
| Filters | 446 | 443 | `afifo`, `ass`, `derain`, `dnn_classify`, `dnn_detect`, `dnn_processing`, `fifo`, `ladspa`, `sr`, `subtitles` | No. It uses `buffer`, `yadif` and `buffersink` |
| Bitstream filters | 44 | 49 | `mp3decomp` | No, it uses none |

New are, among others, the decoders for VVC, APV, ProRes RAW and RV60.

**Streams.** The add-on never gives FFmpeg an address. It reads from the `BDataIO` it gets; for `http` and `https` that is Haiku's `http_streamer`. FFmpeg opens addresses only for the parts that a playlist names. The demuxers `hls`, `dash`, `rtsp`, `sdp` and `concat` and the protocols `http`, `https`, `tls`, `rtp` and `crypto` are in both builds. RTSP needs an address, so the add-on cannot reach it, as before.

**OpenSSL.** FFmpeg 8.1.4 takes OpenSSL 3 without `--enable-version3` and `--enable-nonfree` as long as `--enable-gpl` is off. The line in `configure`:

```
{ enabled gplv3 || ! enabled gpl || enabled nonfree || die "ERROR: OpenSSL >=3.0.0 requires --enable-version3"; }
```

## Security updates

HaikuPorts no longer does this for us. FFmpeg announces releases on https://ffmpeg.org/ and lists the fixes at https://ffmpeg.org/security.html. Look there at every R5 release, and when an R5 build of Mesa is updated.

A new 8.1.x:

1. Put the version and the sha256 of the `.tar.xz` in `distro/ffmpeg/pins.sh`, and set `FFMPEG_REV` to 1. Check FFmpeg's signature on the archive.
2. Read `Changelog` from the old version on, and look in `configure` whether the licence rules changed.
3. Run `distro/ffmpeg/build-ffmpeg.sh`. It stops when the licence line, a library name, a symbol version or an option is not what we ask for.
4. Run `scripts/ffmpeg-formats.py <old lib folder> <new lib folder>`. It ends with 1 when something is gone; write in `CHANGELOG.md` why that is all right.
5. Run `distro/ffmpeg/test/build.sh`, with HaikuPorts' `ffmpeg8` of the same version when there is one.
6. Upload the packages and the source archive, after the owner's yes (`distro/packages/README.md`), and change the version in `scripts/pin-haikuports-list.sh`.
7. Build the image; play a file of each kind, and save one.

A new major version changes the numbers behind the library names and may drop calls that the add-on uses. That is a change of its own, with a look at the code.

## Way back

The add-on also builds with `ffmpeg6`. `distro/rest/build/jam/BuildFeatures` takes `r5_ffmpeg_devel` when it is in the package list and `ffmpeg6_devel` otherwise.
