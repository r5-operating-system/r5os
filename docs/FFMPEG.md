<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# R5's own FFmpeg

The Media Kit plays and saves most sound and video through one add-on, `ffmpeg`, that links FFmpeg. R5 builds that FFmpeg itself, because HaikuPorts' builds have no Vulkan, and Vulkan is how the graphics card is to decode video (`docs/design/VIDEO-DECODE.md`). The licences are in `docs/FFMPEG-LICENSE-REPORT.md`.

| What | Where |
|---|---|
| Version, sha256 and the packages it is built with | `distro/ffmpeg/pins.sh` |
| The build, in WSL | `distro/ffmpeg/build-ffmpeg.sh` |
| The licence check of every compiled file, and the notices | `distro/ffmpeg/notices.py` |
| What goes into the add-on's package | `distro/rest/build/jam/BuildFeatures` and `packages/HaikuDataTranslators` |
| Our one patch: own names for the symbol versions | `distro/ffmpeg/patches/` |
| The add-on's files that differ from Haiku's | `distro/media/src/add-ons/media/plugins/ffmpeg/` |
| What a build can do, and the difference with another one | `scripts/ffmpeg-formats.py` |
| Test with two FFmpegs in one process | `distro/ffmpeg/test/` |

## Names of our own

The libraries are called `libavcodec_r5.so.62` and so on, and their symbol versions `LIBAVCODEC_R5_62`. HaikuPorts' `ffmpeg8` has the same FFmpeg version, so without this the two could not be installed together. A program that is linked with `ffmpeg8` and plays a sound has both in one process. R5's `runtime_loader` compares the version name of a symbol, so each library finds its own side. `distro/ffmpeg/test/build.sh` builds a program that shows it.

## Where the libraries are

They are in `haiku_datatranslators`, the package of the add-on, in `/boot/system/lib`. The recipe's own packages, `r5_ffmpeg` and `r5_ffmpeg_devel`, are only inputs of the build. Nothing on the image asks for them.

The reason is the update service. It replaces the packages that a computer has and skips a listed package that the computer does not have (`plan_update()` in `distro/update/server/Install.cpp`). A separate `r5_ffmpeg` would never arrive.

`haiku_datatranslators` names no `lib:` in its `provides`, so no other package can come to depend on these libraries. It does require the ten libraries that they are linked with. That list is in its package info and in `build-ffmpeg.sh`; change both together.

**An update from Alpha 1** goes like this in the code. `haiku_datatranslators` is on every R5 computer and its hash differs, so it is downloaded. `commit_update()` puts all changed packages in one transaction: the new file is activated and the old one deactivated. package_daemon hands that to packagefs in one call, and `Volume::_ChangeActivation()` loads the new packages first, then swaps them under one lock, and puts the old ones back when that fails. The old add-on therefore goes out together with the arrival of the new one and its libraries. `ffmpeg6` is not in the new list, so it stays on that computer, with the packages it requires. Those include everything that ours needs: Alpha 1's `ffmpeg6-6.1.5-2` asks for bzip2, dav1d, game_music_emu, libiconv, liblzma, libopenmpt, OpenSSL 3, libtheora, libxml2 and zlib, and also for what brings `libvorbisfile` and `libharfbuzz`. Going back to the older state puts the old add-on back, which finds `ffmpeg6` still there.

The minimum image has no media plugins. Its `haiku_datatranslators` gets no FFmpeg and asks for nothing new.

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
| Filters | 446 | 441 | `afifo`, `ass`, `codecview`, `derain`, `dnn_classify`, `dnn_detect`, `dnn_processing`, `fifo`, `ladspa`, `sr`, `subtitles` | No. It uses `buffer`, `yadif` and `buffersink` |
| Bitstream filters | 44 | 49 | `mp3decomp` | No, it uses none |

New are, among others, the decoders for VVC, APV, ProRes RAW and RV60.

**Streams.** The add-on never gives FFmpeg an address. It reads from the `BDataIO` it gets; for `http` and `https` that is Haiku's `http_streamer`. FFmpeg opens addresses only for the parts that a playlist names. The demuxers `hls`, `dash`, `rtsp`, `sdp` and `concat` and the protocols `http`, `https`, `tls`, `rtp` and `crypto` are in both builds. RTSP needs an address, so the add-on cannot reach it, as before.

**OpenSSL.** FFmpeg 8.1.4 takes OpenSSL 3 without `--enable-version3` and `--enable-nonfree` as long as `--enable-gpl` is off. The line in `configure`:

```
{ enabled gplv3 || ! enabled gpl || enabled nonfree || die "ERROR: OpenSSL >=3.0.0 requires --enable-version3"; }
```

## Saving

`AVCodecEncoder` gets the samples of all channels next to each other, as the Media Kit has them. AAC and AC-3 want each channel by itself, so it converts them with libswresample; the type of the samples stays the same. When a track is made, `AVFormatWriter` opens an encoder for a moment to read the setup data that FLAC and AAC have in the header of the file.

`Encoder::Flush()` writes what the codec still holds. `BMediaTrack::Flush()` and `BMediaFile::CloseFile()` call it. A packet can have two times, one for decoding and one for showing; `AVCodecEncoder` gives both to `AVFormatWriter` in `media_encode_info::file_format_data` (`packet_times` in `AVCodecEncoder.h`). `scripts/test-media-encoder.sh` tests saving and reading on the host.

## Video on the graphics card

`AVCodecDecoder` can let FFmpeg decode H.264, H.265, VP9 and AV1 through Vulkan. MediaPlayer does this by itself when the kernel says that a card has a video engine that takes work. Other programs use the processor. A file `Media/video_decoding` in the person's settings folder changes it for all programs, `true` for the graphics card and `false` for the processor:

```
hardware false
```

The file is read for every video that is opened. `HardwareVideo.cpp` reads it and keeps the one Vulkan device of the program. The names that start with `test_` are for tests:

| Setting | What it does |
|---|---|
| `test_fail_picture 20` | The graphics card fails at picture 20. The video must go on without a difference |
| `test_pretend true` | The processor stands in for the graphics card, so the switch can be tested without one |
| `test_any_codec true` | Also the formats that FFmpeg decodes with ordinary shaders, such as FFV1. These need no video engine |

The system log says when the processor takes over, after how many pictures and why. `GetCodecInfo()` adds "(graphics card)" to the long name of the codec while the card decodes.

The first time a card is used for a format, the add-on lets it decode a film of 12 small pictures and compares each one with a known checksum (`VideoCheck.cpp`). When one is wrong, the card gives an error or a picture is missing, the processor decodes that format, and the log has one line about it. The answer is kept in the file `video_check` in the person's cache folder. The check is done again when R5, Mesa, the card or its firmware changes; take the file away to do it by hand. "began" in that file means that the check never ended, for instance because the computer stopped. The card is then not tried again for that format.

There are films for H.264, H.265, VP9 and AV1 with 8 bits, and for the last three with 10 bits, all 4:2:0. The processor decodes any other kind, unless `test_any_codec` is on. The films are in `VideoCheckFilms.h`, which `scripts/make-video-check.sh` writes. The check finds a card that decodes wrongly; it cannot find every fault that a longer film would show.

When the card fails, the decoder opens the software codec and sends the packets since the last key frame again. Every packet has a number that comes back with its picture (`AV_CODEC_FLAG_COPY_OPAQUE`), so pictures that the application already has are left out. `scripts/test-media-encoder.sh` runs `test-media-video.cpp` for this, on the videos that it makes or on files that you name.

FFmpeg 8.1.4 decodes FFV1 with its Golomb coder wrongly with Lavapipe, also without the add-on. Make a test file with `-coder range_def`.

### Showing it without a copy

MediaPlayer can let the graphics card show the video as well, through `BVideoView` of the Graphics Kit (`docs/LIBR5.md`). This is for every video, also one that the processor decodes: the graphics card then makes the colours and the size. It is off. It has lines of its own in the same file:

```
show true
```

MediaPlayer reads this when its window opens. Without a graphics card, or when the card stops working, it goes back to bitmaps by itself. The card can still decode then, also when `gpu_present false` keeps it out of windows; each picture is copied. The log says which of the two it is. `test_show_software true` accepts the processor as a graphics card, for a test on a computer without one.

`AVCodecDecoder::Perform()` answers `B_DECODER_READ_PICTURE` with the planes of the picture, in memory or as a Vulkan image, and what is needed to draw them (`DecodedPicture.cpp`). A format that the Graphics Kit cannot draw is converted to `BGR0` first. The interlaced filter stays on the processor. `scripts/test-media-encoder.sh` runs `test-video-view.cpp`, which compares the pictures with libswscale and with the formula, and `test-video-supplier.cpp` for MediaPlayer's switch between pictures and bitmaps.

## Security updates

HaikuPorts no longer does this for us. FFmpeg announces releases on https://ffmpeg.org/ and lists the fixes at https://ffmpeg.org/security.html. Look there at every R5 release, and when an R5 build of Mesa is updated.

A new 8.1.x:

1. Put the version and the sha256 of the `.tar.xz` in `distro/ffmpeg/pins.sh`, and set `FFMPEG_REV` to 1. Check FFmpeg's signature on the archive.
2. Read `Changelog` from the old version on, and look in `configure` whether the licence rules changed.
3. Run `distro/ffmpeg/build-ffmpeg.sh`. It stops when the licence line, the licence of a compiled file, a library name, a symbol version or an option is not what we ask for.
4. Run `scripts/ffmpeg-formats.py <old lib folder> <new lib folder>`. It ends with 1 when something is gone; write in `CHANGELOG.md` why that is all right.
5. Run `distro/ffmpeg/test/build.sh`, with HaikuPorts' `ffmpeg8` of the same version when there is one.
6. Upload the packages and the source archive, after the owner's yes (`distro/packages/README.md`), and change the version in `scripts/pin-haikuports-list.sh`.
7. Build the image; play a file of each kind, and save one.

A new major version changes the numbers behind the library names, which are also in `BuildFeatures`, and may drop calls that the add-on uses. That is a change of its own, with a look at the code.

## Way back

The add-on also builds with `ffmpeg6`. `distro/rest/build/jam/BuildFeatures` takes `r5_ffmpeg_devel` when it is in the package list and `ffmpeg6_devel` otherwise. With `ffmpeg6` the package `haiku_datatranslators` is the one of before: no libraries in it, and it asks for `lib:libavcodec`.

To go back, take the two `r5_ffmpeg` lines out of `scripts/pin-haikuports-list.sh`. The lines `ffmpeg6` and `ffmpeg6_devel` must be in the package list then. They still are; leave them there. Without either `_devel` package the add-on is not built and the image cannot play anything. The licence texts name FFmpeg 8.1.4 and have to go back in the same change: `distro/about/licenses.txt`, `AboutContent.cpp`, `THIRD_PARTY_NOTICES.md` and `docs/LICENSING.md`.
