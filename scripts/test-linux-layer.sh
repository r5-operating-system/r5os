#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Builds the layer of docs/design/GPU-LINUX-CORE.md for this PC and tests it
# without a card: locks, threads, fences, memory, trees, tables, and the calls
# that reach a card. The same C files run in the kernel; host.c and host_card.c
# in scripts/linux-layer-test stand in for Haiku and for a card.
# Runs in WSL or Linux, in a folder of its own.
#   scripts/test-linux-layer.sh [seconds of the crowded test, default 5]
# With LINUX_SRC=<Linux's source> it also builds one unchanged file of Linux
# on the layer, drivers/gpu/drm/drm_mm.c (MIT), and uses it.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LAYER="$ROOT/distro/graphics/linux-layer"
PORTED="$ROOT/distro/third_party/linux-layer"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT

# Every Linux header name that a file asks for and the layer does not have
# is an empty file: r5_linux.h comes first and has it all.
mkdir -p "$OUT/names/linux" "$OUT/names/sys"
for name in $(sed -n 's/^#include <\(\(linux\|sys\)\/[^>]*\)>.*/\1/p' \
		"$LAYER"/src/*.c "$LAYER"/include/*.h "$PORTED"/src/*.c \
		"$PORTED"/include/*/*.h "$ROOT"/scripts/linux-layer-test/{test,memory,card}.c \
		| sort -u); do
	[ -e "$PORTED/include/$name" ] || : > "$OUT/names/$name"
done

TESTS=("$ROOT"/scripts/linux-layer-test/{test,memory,card}.c)
WITH=()
if [ -n "${LINUX_SRC:-}" ]; then
	mkdir -p "$OUT/names/drm"
	cp "$LINUX_SRC/include/drm/drm_mm.h" "$OUT/names/drm/"
	echo 'struct drm_printer; void drm_printf(struct drm_printer*, const char*, ...);' \
		> "$OUT/names/drm/drm_print.h"
	for name in $(sed -n 's/^#include <\(linux\/[^>]*\)>.*/\1/p' \
			"$LINUX_SRC/drivers/gpu/drm/drm_mm.c" "$OUT/names/drm/drm_mm.h"); do
		[ -e "$PORTED/include/$name" ] || : > "$OUT/names/$name"
	done
	TESTS+=("$ROOT/scripts/linux-layer-test/linux.c"
		"$LINUX_SRC/drivers/gpu/drm/drm_mm.c")
	WITH=(-DR5_WITH_LINUX)
fi

build()
{
	local out="$OUT/$1"
	shift
	mkdir -p "$out"
	local flags=(-std=gnu11 -g -O1 -MMD -Wall -Wno-unused-function
		-fno-strict-aliasing -fno-omit-frame-pointer "$@")
	local inc=(-nostdinc -isystem "$(gcc -print-file-name=include)"
		-I"$LAYER/include" -I"$PORTED/include" -I"$OUT/names" -include r5_linux.h)
	local file
	for file in "$LAYER"/src/*.c "$PORTED"/src/*.c \
			"${TESTS[@]}"; do
		gcc "${flags[@]}" "${WITH[@]}" -Werror "${inc[@]}" -ffreestanding -c "$file" \
			-o "$out/$(basename "$file" .c).o" &
	done
	for file in host host_card; do
		gcc "${flags[@]}" -Werror -I"$PORTED/include" -I"$LAYER/include" -c \
			"$ROOT/scripts/linux-layer-test/$file.c" -o "$out/$file.o" &
	done
	local job
	for job in $(jobs -p); do
		wait "$job"
	done
	gcc "$@" "$out"/*.o -lpthread -o "$out/test"
}

build plain -fsanitize=address,undefined &
address=$!
build races -fsanitize=thread
wait "$address"
python3 "$ROOT/scripts/linux-core.py" deps "$OUT/plain" \
	--toolchain /usr/lib/gcc --toolchain /usr/include --toolchain "$OUT/names" \
	${LINUX_SRC:+--toolchain "$LINUX_SRC"}

# At the same time: one watches the memory, the other the races.
SECONDS_LONG="${1:-5}"
timeout $((SECONDS_LONG + 40)) "$OUT/plain/test" "$SECONDS_LONG" \
	> "$OUT/plain.txt" 2>&1 &
memory=$!
result=0
timeout $((SECONDS_LONG + 40)) "$OUT/races/test" "$SECONDS_LONG" \
	> "$OUT/races.txt" 2>&1 || result=1
wait "$memory" || result=1
echo "== memory"; cat "$OUT/plain.txt"
echo "== races"; cat "$OUT/races.txt"
exit "$result"
