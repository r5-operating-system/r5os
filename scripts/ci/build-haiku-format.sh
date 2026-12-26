#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Build haiku-format on a GitHub runner (ubuntu-24.04) into ~/haiku-format, for
# the format check of this repository and of r5-apps. About 16 minutes.
#
#   build-haiku-format.sh          build it
#   build-haiku-format.sh --key    print the key of the Actions cache
set -euo pipefail

HAIKU_FORMAT_COMMIT=210fdb73a7cf0ff31fc662ed087d2817f389a201
LLVM_VERSION=22.1.0
# The downloads are checked before they are built: the binary goes into main's
# cache, which every pull request runs. The tarball's sum is the digest GitHub
# lists for the llvmorg-22.1.0 release asset.
LLVM_SHA256=25d2e2adc4356d758405dd885fcfd6447bce82a90eb78b6b87ce0934bd077173
PATCH_SHA256=31f56879a14106fb84c1690bc2213fb3d024c46877c51ba3c5ad997491100f10

if [[ "${1:-}" == --key ]]; then
	echo "haiku-format-$HAIKU_FORMAT_COMMIT-llvm-$LLVM_VERSION-$LLVM_SHA256-$PATCH_SHA256-ubuntu-24.04"
	exit 0
fi

sudo apt-get update -q
sudo apt-get install -y -q lld clang cmake ninja-build
work="$RUNNER_TEMP/hf"
mkdir -p "$work" ~/haiku-format
cd "$work"
curl -fsSL -o hf.diff \
	"https://raw.githubusercontent.com/owenca/haiku-format/$HAIKU_FORMAT_COMMIT/v$LLVM_VERSION.diff"
src="llvm-project-$LLVM_VERSION.src"
curl -fsSL -o "$src.tar.xz" \
	"https://github.com/llvm/llvm-project/releases/download/llvmorg-$LLVM_VERSION/$src.tar.xz"
echo "$PATCH_SHA256  hf.diff" | sha256sum -c -
echo "$LLVM_SHA256  $src.tar.xz" | sha256sum -c -
mkdir llvm-project
tar -xJf "$src.tar.xz" -C llvm-project --strip-components=1 \
	"$src/clang" "$src/cmake" "$src/llvm" "$src/third-party"
cd llvm-project
patch -N -p1 < ../hf.diff
# The same options as haiku-format's own linux-setup.sh.
cmake -Wno-dev -S llvm -B build -G Ninja \
	-DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
	-DLLVM_USE_LINKER=lld \
	-DCLANG_ENABLE_STATIC_ANALYZER=OFF \
	-DCMAKE_BUILD_TYPE=Release \
	-DLLVM_APPEND_VC_REV=OFF \
	-DLLVM_BUILD_TOOLS=OFF \
	-DLLVM_ENABLE_PROJECTS=clang \
	-DLLVM_INCLUDE_BENCHMARKS=OFF \
	-DLLVM_INCLUDE_EXAMPLES=OFF \
	-DLLVM_TARGETS_TO_BUILD=host
ninja -C build clang-format
cp build/bin/clang-format ~/haiku-format/haiku-format
strip ~/haiku-format/haiku-format
cp clang/tools/clang-format/git-clang-format ~/haiku-format/
chmod +x ~/haiku-format/*
