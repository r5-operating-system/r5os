#!/usr/bin/env bash
# Build an R5OS image. Usage: scripts/build-image.sh [r5-raw|r5-anyboot|r5-vmware]
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PROFILE="${1:-r5-raw}"
GEN="$ROOT/haiku/generated.x86_64"
# Apply and jam under one lock (build-lock.sh).
. "$ROOT/scripts/build-lock.sh"

"$ROOT/scripts/apply-overlay.sh"

if [[ ! -d "$GEN" ]]; then
	mkdir -p "$GEN"
	(
		cd "$GEN"
		../configure \
			--cross-tools-source ../../buildtools \
			--build-cross-tools x86_64 \
			--distro-compatibility compatible
	)
fi

REV="$("$ROOT/scripts/r5-version.sh" --revision)"
. "$ROOT/scripts/haiku-build-dir.sh"
r5_enter_haiku_build_dir "$ROOT/haiku"
jam -sHAIKU_REVISION="$REV" -q "@$PROFILE"
echo "Build finished for @$PROFILE in $GEN ($REV)"
# Still under the lock: remove attribute directories of files that no
# longer exist (#5286). A failure here only warns.
nice -n 19 ionice -c 3 python3 "$ROOT/scripts/clean-build-attributes.py" \
	"$ROOT/haiku" ||
	echo "build-image: attribute cleanup failed, the build is fine" >&2
