#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Make a fresh runner's haiku/ ready for jam, as scripts/build-locked.sh
# does on the WSL tree, for the compile check (docs/design/CI-COMPILE.md):
#
#   prepare-tree.sh <repo root> <toolchain dir> <wrapper dir>
#
# 1. Compiler wrappers in <wrapper dir> that run every compile through
#    ccache (Haiku's jam has no ccache switch; configure takes the wrapped
#    tools as a --cross-tools-prefix, and the host compiler as CC).
# 2. configure in haiku/generated.x86_64 with the cached cross tools.
# 3. scripts/apply-overlay.sh: distro/ into haiku/. The runner has one tree
#    and one build, so the shared-tree lock is not taken
#    (R5_BUILD_LOCK_HELD) and the tree-owner record lives in a temporary
#    folder.
# 4. The files scripts/jam-r5-raw.sh writes before it runs jam.
set -euo pipefail
ROOT="$(cd "${1:?repo root}" && pwd)"
TC="$(cd "${2:?toolchain dir}" && pwd)"
WRAP="${3:?wrapper dir}"
HAIKU="$ROOT/haiku"
GEN="$HAIKU/generated.x86_64"
cross="$TC/cross-tools-x86_64/bin"

mkdir -p "$WRAP"
WRAP="$(cd "$WRAP" && pwd)"
wrapper() {
	printf '#!/bin/sh\nexec ccache %s "$@"\n' "$2" > "$WRAP/$1"
	chmod 755 "$WRAP/$1"
}
wrapper host-gcc "$(command -v gcc)"
for tool in "$cross"/x86_64-unknown-haiku-*; do
	name="$(basename "$tool")"
	case "$name" in
		*-gcc|*-g++|*-c++|*-cc)
			wrapper "$name" "$tool"
			;;
		*)
			ln -sf "$tool" "$WRAP/$name"
			;;
	esac
done

mkdir -p "$GEN"
(
	cd "$GEN"
	CC="$WRAP/host-gcc" ../configure \
		--cross-tools-prefix "$WRAP/x86_64-unknown-haiku-" \
		--distro-compatibility compatible
)

export R5_BUILD_LOCK_HELD=1
export R5_TREE_OWNER_DIR="${RUNNER_TEMP:-/tmp}/r5-tree-owner"
bash "$ROOT/scripts/apply-overlay.sh"

# The rest of what scripts/jam-r5-raw.sh writes before jam.
ver="$(bash "$ROOT/scripts/r5-version.sh")"
build="$(bash "$ROOT/scripts/r5-version.sh" --build)"
rev="$(bash "$ROOT/scripts/r5-version.sh" --revision)"
printf '%s\n' "$rev" > "$GEN/build/haiku-revision"
TZ=Europe/Amsterdam date '+%-d %b %Y, %H:%M' > "$GEN/build/r5-build-date"
sed 's/\r$//' "$ROOT/distro/WHATSNEW" > "$HAIKU/src/apps/aboutsystem/r5_whatsnew.txt"
printf '#define KDEBUG_LEVEL 0\n' > "$HAIKU/build/config_headers/r5_kdebug_level.h"
echo "prepare-tree: R5 $ver build $build, HAIKU_REVISION=$rev"
