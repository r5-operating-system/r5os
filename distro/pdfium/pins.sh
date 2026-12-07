# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# The one place where the PDFium version is pinned. PDFium publishes no
# tarballs; git's hash covers the content, so a fetch by hash is the
# integrity check. The dependency revisions are the ones PDFium's DEPS
# names for this commit (fetch-pdfium.sh checks that), except HarfBuzz:
# R5 builds PDFium against the HarfBuzz release Writan already uses
# (distro/third_party/harfbuzz, 14.2.0), so R5 carries one HarfBuzz version.

PDFIUM_BRANCH=chromium/8206
PDFIUM_COMMIT=9469fd74d12d2ed03cbbf600962d95cb032bf7b9
PDFIUM_DATE=2026-12-04
PDFIUM_VERSION=8206.0
PDFIUM_URL=https://pdfium.googlesource.com/pdfium

CHROMIUM_GIT=https://chromium.googlesource.com
BUILD_COMMIT=25b83e4e27227b1121cf83fd1cd89a7c81a59afd
BUILDTOOLS_COMMIT=d0d4c192e3c718016b3a0c5d44ccec632bccfe96
ABSEIL_COMMIT=56722f9eb6f40fb1a140caffd36e8f1f61b57aaf
HIGHWAY_COMMIT=2607d3b5b0113992fe84d3848859eae13b3b52c1
LIBYUV_COMMIT=1e2e3a35993609da1d89ac170b907719d555f4b3
FAST_FLOAT_COMMIT=42f254836ee416ffcf2f4e6576260003ac33d48c
DRAGONBOX_COMMIT=beeeef91cf6fef89a4d4ba5e95d47ca64ccb3a44

# HarfBuzz 14.2.0, the release in distro/third_party/harfbuzz.
HARFBUZZ_COMMIT=b0ffab42d473eb380ad0fcf42730e0f1868cbc97
HARFBUZZ_URL=https://github.com/harfbuzz/harfbuzz

# gn, the revision PDFium's DEPS names (gn_version), built from source on
# the build host (no downloaded binary). Skia's gn is too old for PDFium.
GN_COMMIT=98f6dd2be85d0eba8f31ee3ad1def5402383cff3
GN_URL=https://gn.googlesource.com/gn

# Build directory in WSL, outside the Haiku tree. ninja is Mesa's.
PDFIUM_WORK=${PDFIUM_WORK:-/home/nickr/r5os/pdfium-build}
GN=$PDFIUM_WORK/gn-src/out/gn
HAIKU=${HAIKU:-/home/nickr/r5os/haiku}
CROSS=$HAIKU/generated.x86_64/cross-tools-x86_64
BUILD_PACKAGES=$HAIKU/generated.x86_64/build_packages
NINJA=${NINJA:-/home/nickr/r5os/mesa-build/ninja}
