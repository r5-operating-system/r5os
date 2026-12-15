#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Build the x86_64 cross compiler (binutils + gcc from Haiku's buildtools)
# and Haiku's jam into one folder, for the compile check
# (docs/design/CI-COMPILE.md). Only runs when the Actions cache has no copy
# for this buildtools commit; it takes about half an hour.
#
#   build-toolchain.sh <repo root> <buildtools commit> <out dir>
#
# <out dir> gets cross-tools-x86_64/ (what configure --build-cross-tools
# makes) and bin/jam. Read-only on the repository.
set -euo pipefail
ROOT="$(cd "${1:?repo root}" && pwd)"
SHA="${2:?buildtools commit}"
OUT="${3:?out dir}"

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

# One commit, no history: buildtools is large (gcc, binutils sources).
git init -q "$work/buildtools"
git -C "$work/buildtools" fetch -q --depth=1 --no-tags \
	https://github.com/haiku/buildtools.git "$SHA"
git -C "$work/buildtools" checkout -q FETCH_HEAD

mkdir -p "$OUT/bin"
# As scripts/setup-wsl.sh builds it.
make -s -C "$work/buildtools/jam"
(cd "$work/buildtools/jam" && ./jam0 -sBINDIR="$OUT/bin" install)

# configure builds the tools in <its output folder>/cross-tools-x86_64.
# Run it in <out dir> itself, so gcc is built at the path it is used from
# (the restored cache has the same path); the rest it writes there is
# removed.
(
	cd "$OUT"
	"$ROOT/haiku/configure" --cross-tools-source "$work/buildtools" \
		--build-cross-tools x86_64 -j"$(nproc)" \
		--distro-compatibility compatible
)
rm -rf "$OUT/build" "$OUT/Jamfile"
echo "$SHA" > "$OUT/buildtools-commit"
"$OUT/cross-tools-x86_64/bin/x86_64-unknown-haiku-gcc" --version | head -1
"$OUT/bin/jam" -v | head -1 || true
du -sh "$OUT"
