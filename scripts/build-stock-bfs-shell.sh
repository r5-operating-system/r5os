#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Builds bfs_shell from unmodified Haiku, for HAIKU_STOCK_BFS_SHELL of
# scripts/bfs-phase0-test.py: the test checks that Haiku's own BFS still
# reads what R5's BFS wrote. Run it in WSL as your own user (no root).
#
# The Haiku revision is pinned to the upstream base of the shared WSL tree
# (~/r5os/haiku, HEAD 91410713bc31 on 15 Dec 2026). The source goes into its
# own folder, a clone that borrows the shared tree's objects (git clone
# --shared, which only reads them); without that commit there it clones
# from github.com/haiku/haiku. The shared tree, its working files and its
# generated folder are never changed. The build is a host-only configure in
# <folder>/generated.stock, jam target <build>bfs_shell.
#
# Expected time: about 1 minute for the clone and checkout from the shared
# objects (much longer from GitHub), then 5 to 15 minutes for the build.
# Not measured yet. A second run reuses both.
#
# Prints the path of the binary as its last line.
#
# Usage: scripts/build-stock-bfs-shell.sh [folder]
#   folder: default ~/r5os/stock-haiku-<revision>
# Environment: JAM (default ~/bin/jam, the jam the shared tree uses),
#   JOBS (default nproc).

set -euo pipefail

REV=91410713bc319343ef3cbacd40bffce0587a21fd
SHARED="$HOME/r5os/haiku"
SRC="${1:-$HOME/r5os/stock-haiku-${REV:0:12}}"
JAM="${JAM:-$HOME/bin/jam}"
JOBS="${JOBS:-$(nproc)}"

case "$SRC" in
	"$SHARED"|"$SHARED"/*)
		echo "refusing to build inside the shared tree: $SRC" >&2
		exit 1
		;;
esac
[ -x "$JAM" ] || { echo "no jam at $JAM (set JAM)" >&2; exit 1; }

if [ ! -d "$SRC/.git" ]; then
	if git -C "$SHARED" cat-file -e "$REV^{commit}" 2> /dev/null; then
		git clone --quiet --no-checkout --shared "$SHARED" "$SRC"
	else
		git clone --quiet --no-checkout https://github.com/haiku/haiku.git \
			"$SRC"
	fi
fi

git -C "$SRC" -c advice.detachedHead=false checkout --quiet --force "$REV"
# Unmodified: the checkout is exactly the pinned commit, nothing added
# (generated.stock is the only untracked folder).
if [ "$(git -C "$SRC" rev-parse HEAD)" != "$REV" ] \
		|| [ -n "$(git -C "$SRC" status --porcelain --untracked-files=all \
			-- . ':!generated.stock')" ]; then
	echo "$SRC is not a clean checkout of $REV" >&2
	exit 1
fi

OUT="$SRC/generated.stock"
mkdir -p "$OUT"
cd "$OUT"
[ -f build/BuildConfig ] || ../configure --host-only
"$JAM" -q -j"$JOBS" '<build>bfs_shell'

BIN="$(find "$OUT/objects" -type f -name bfs_shell -perm -u+x | head -1)"
[ -n "$BIN" ] || { echo "bfs_shell was not built" >&2; exit 1; }
echo "export HAIKU_STOCK_BFS_SHELL=$BIN"
echo "$BIN"
