#!/bin/sh
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Fetch PDFium and the dependencies R5's build uses, each by commit hash,
# into $PDFIUM_WORK. Run in WSL. Nothing here goes into git.
#
# Not fetched, on purpose: V8, XFA, ICU, FreeType, zlib, libpng and
# libjpeg-turbo (the system copies are used, distro/pdfium/gn), Skia,
# partition_alloc, brotli, the Rust crates and the test data.

set -e
HERE=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
. "$HERE/pins.sh"

fetch() {
	# fetch <dir> <url> <commit>: a shallow fetch of exactly one commit.
	if [ -d "$1/.git" ] && [ "$(git -C "$1" rev-parse HEAD)" = "$3" ]; then
		echo "fetch: $1 at $3"
		return
	fi
	rm -rf "$1"
	mkdir -p "$1"
	git -C "$1" init -q
	git -C "$1" fetch -q --depth 1 "$2" "$3"
	git -C "$1" -c advice.detachedHead=false checkout -q FETCH_HEAD
	test "$(git -C "$1" rev-parse HEAD)" = "$3"
	echo "fetch: $1 at $3"
}

P=$PDFIUM_WORK/pdfium
mkdir -p "$PDFIUM_WORK"
fetch "$P" "$PDFIUM_URL" "$PDFIUM_COMMIT"

# DEPS must name the revisions pinned here.
for rev in $BUILD_COMMIT $BUILDTOOLS_COMMIT $ABSEIL_COMMIT $HIGHWAY_COMMIT \
		$LIBYUV_COMMIT $FAST_FLOAT_COMMIT $DRAGONBOX_COMMIT; do
	grep -q "'$rev'" "$P/DEPS" || { echo "DEPS does not name $rev"; exit 1; }
done

fetch "$P/build" "$CHROMIUM_GIT/chromium/src/build.git" "$BUILD_COMMIT"
fetch "$P/buildtools" "$CHROMIUM_GIT/chromium/src/buildtools.git" \
	"$BUILDTOOLS_COMMIT"
fetch "$P/third_party/abseil-cpp" \
	"$CHROMIUM_GIT/chromium/src/third_party/abseil-cpp.git" "$ABSEIL_COMMIT"
fetch "$P/third_party/highway/src" \
	"$CHROMIUM_GIT/external/github.com/google/highway.git" "$HIGHWAY_COMMIT"
fetch "$P/third_party/libyuv" "$CHROMIUM_GIT/libyuv/libyuv.git" \
	"$LIBYUV_COMMIT"
fetch "$P/third_party/fast_float/src" \
	"$CHROMIUM_GIT/external/github.com/fastfloat/fast_float.git" \
	"$FAST_FLOAT_COMMIT"
fetch "$P/third_party/dragonbox/src" \
	"$CHROMIUM_GIT/external/github.com/jk-jeon/dragonbox.git" \
	"$DRAGONBOX_COMMIT"
fetch "$P/third_party/harfbuzz/src" "$HARFBUZZ_URL" "$HARFBUZZ_COMMIT"
grep -q "14.2.0" "$P/third_party/harfbuzz/src/meson.build"

grep -q "git_revision:$GN_COMMIT" "$P/DEPS" || { echo "DEPS does not name gn $GN_COMMIT"; exit 1; }
fetch "$PDFIUM_WORK/gn-src" "$GN_URL" "$GN_COMMIT"
if [ ! -x "$GN" ]; then
	# gn is a build-host tool; the host g++ builds it (--allow-warnings:
	# the WSL g++ warns where gn's clang does not). A shallow clone has no
	# history for gen.py to count, so the version header names the pinned
	# commit instead (as distro/skia/fetch-skia.sh does).
	(cd "$PDFIUM_WORK/gn-src" \
		&& CC=gcc CXX=g++ AR=ar python3 build/gen.py --no-last-commit-position --allow-warnings \
		&& printf '#ifndef OUT_LAST_COMMIT_POSITION_H_\n#define OUT_LAST_COMMIT_POSITION_H_\n#define LAST_COMMIT_POSITION_NUM 0\n#define LAST_COMMIT_POSITION "0 (%s)"\n#endif\n' \
			"$(echo $GN_COMMIT | cut -c1-12)" > out/last_commit_position.h \
		&& "$NINJA" -C out gn)
fi
"$GN" --version
