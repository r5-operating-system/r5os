# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The one place where R5's FFmpeg and the packages it is built with are
# pinned (docs/design/VIDEO-DECODE.md, step A1). How to take a new 8.1.x:
# docs/FFMPEG.md, "Security updates".

FFMPEG_VER=8.1.4
FFMPEG_REV=1
FFMPEG_SHA=8155bdaf6640bfcec206d543a152832d1737a225eb64edf7d9e4f912f0f04bac
FFMPEG_URL="https://ffmpeg.org/releases/ffmpeg-${FFMPEG_VER}.tar.xz"

# Build inputs: the same HaikuPorts files the image installs, with their
# headers. build-packages is the snapshot that Haiku's build uses.
HP_BUILD=https://eu.hpkg.haiku-os.org/haikuports/master/build-packages/packages
HP_CURRENT=https://eu.hpkg.haiku-os.org/haikuports/master/x86_64/current/packages
FFMPEG_DEPS=(
	"$HP_BUILD bzip2-1.0.8-3 155cfee9c39192b64b9900636d56d78017e4c1425e9e78fc3ae797e5f5a75b4f"
	"$HP_BUILD bzip2_devel-1.0.8-3 513c9235795a9276e1fc1f9b19ac237a4e0b8540fcae5c11adb75415e9a784a4"
	"$HP_BUILD dav1d-1.5.4-2 02b06d69175c8282ab40762cddf06f85f086a932ef35e11d87cad21bdf95b10c"
	"$HP_BUILD dav1d_devel-1.5.4-2 ae6469221c3bfb8a63aa383ebec9497bf9f1ee670d5dbd44eebbad19bb0e6ed7"
	"$HP_BUILD game_music_emu-0.6.5-1 27d4e9cc6bb0889079c3cd1d9e132e64cae5b57e76ce7d737e0448a90863ea83"
	"$HP_BUILD game_music_emu_devel-0.6.5-1 7af0207396cb131f84da07440ae7ca027bc6aaa3f2ffcd85a3024f1ed99321e5"
	"$HP_BUILD libiconv-1.18-1 7d4d895f03f6146d2b4b58d07d55e45b308756e6b22374db6b86ffddce69b2a0"
	"$HP_BUILD libogg-1.3.6-2 f5ce34e5ef6de12f51255ca1d4578522408f7251df4fc8add4815b3155224f57"
	"$HP_BUILD libogg_devel-1.3.6-2 560c8fe0389eb2dfeb50a0c1eddabfa549582bbf839c4a04d84787150e132c64"
	"$HP_BUILD libopenmpt-0.8.3-1 f45e6ff57c294f445a7cb3236c07e0feeff8fef51ab4b3980639a84f437eedb6"
	"$HP_CURRENT libopenmpt_devel-0.8.3-1 189248349388e5413ca36ffddccfb04310838314a0b7aaaaf9bc0386b438b223"
	"$HP_BUILD libtheora-1.1.1-8 0ac9278a2663884a17bf764fac582bf7b69146479e9502052a25469eb24e474d"
	"$HP_BUILD libtheora_devel-1.1.1-8 8b728515d8b4bba73958f5e4780dd99682c67b4f60a367dc9df3e7d27a93d9f1"
	"$HP_BUILD libxml2-2.15.3-1 4071cae96aaf3c26a96e459ae7cbc457aa8c7d3187ec6dd39e8931134d583722"
	"$HP_BUILD libxml2_devel-2.15.3-1 219abf83eef1ec890ddc77499de9e37c5187b4ba7fdb9431615bebb8f1a4bd12"
	"$HP_CURRENT openssl3-3.5.10-1 af8efda874888f60c889467733e4b09c543f09a62e6b984914f506cb96a9530d"
	"$HP_CURRENT openssl3_devel-3.5.10-1 ac760f85ac421603ca10575f0ca7a1225e946a2e8d5b5413addbf667a32edbb5"
	"$HP_BUILD xz_utils-5.8.3-1 9958f4d4b7e7c5eb2fe3b146dd42be49728336e138c78098ee9451f29b2fb940"
	"$HP_BUILD xz_utils_devel-5.8.3-1 0c722d1fc0c667d2c0b958bf254abecbaf2eeb60328d1e57f89a989e34bad9cb"
	"$HP_BUILD zlib-1.3.2-1 daaa0f4edf8759d4b03063da93c095708d4a687815a2bdfcad17cfd852fccd98"
	"$HP_BUILD zlib_devel-1.3.2-1 813a8bd1f934bee607936f0028d67f14c8c939da6447a351430c67ea66df7901"
)

# The header files of Vulkan 1.4.367, as distro/vulkan/build-loader.sh put
# them there. Only to build; FFmpeg opens libvulkan at run time.
FFMPEG_VULKAN_HEADERS=${FFMPEG_VULKAN_HEADERS:-/home/nickr/r5os/mesa-build/Vulkan-Headers-1.4.367/include}

# Build folder in WSL, outside the Haiku tree.
FFMPEG_WORK=${FFMPEG_WORK:-/home/nickr/r5os/ffmpeg-build}
HAIKU=${HAIKU:-/home/nickr/r5os/haiku}
