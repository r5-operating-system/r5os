#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Builds the layer of docs/design/GPU-LINUX-CORE.md for this PC and tests it
# without a card: locks, threads, fences, memory, trees, tables, and the calls
# that reach a card, files and sharing. The same C files run in the kernel;
# the files host*.c in scripts/linux-layer-test stand in for Haiku, a card and a
# program.
# Runs in WSL or Linux, in a folder of its own.
#   scripts/test-linux-layer.sh [seconds of the crowded test, default 5] [repeats]
# With repeats (2 is enough here) every part also runs again on its own, and may
# leave nothing behind.
# With LINUX_SRC=<Linux's source> it also builds unchanged files of Linux on the
# layer: every shared file that docs/design/gpu-linux-core/i915-7.3.11.tsv takes,
# so the whole of DRM without its screen half, TTM and dma-resv.c. A made-up
# driver runs on it. Sharing a buffer and R5's struct drm_device need Linux's own
# headers, so only then those are tested.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LAYER="$ROOT/distro/graphics/linux-layer"
PORTED="$ROOT/distro/third_party/linux-layer"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT

TESTS=("$ROOT"/scripts/linux-layer-test/{test,names,amd,calculate,promises,memory,card,files,mmap,shell_card}.c)
# R5's shell, between the calls of a program and the core of a driver
SHELL_INC=(-I"$ROOT/scripts/gpu-host" -I"$ROOT/distro/graphics/gpu-shell"
	-I"$ROOT/distro/graphics/headers/private/r5gpu")
# these three stand on files of Linux with a free licence that are not copied here
SHARING="$PORTED/src/dma-buf.c"
MANAGED="$LAYER/src/r5_drm_managed.c"
RANGES="$LAYER/src/r5_ttm_range.c"
mkdir "$OUT/linux" "$OUT/names"
WITH=()
LINUX_HEADERS=()
if [ -n "${LINUX_SRC:-}" ]; then
	source "$ROOT/scripts/linux-layer-files.sh"
	for driver in i915 amdgpu; do
		python3 "$ROOT/scripts/linux-core.py" headers "$LINUX_SRC" \
			"$(list_of "$driver")" "$OUT/linux"
	done
	TESTS+=("$ROOT"/scripts/linux-layer-test/{linux,drm,share,core,ttm,screen}.c
		"${LINUX_FILES[@]}" "$LAYER"/drm/*.c "$LAYER"/no_screen/*.c)
	WITH=(-DR5_WITH_LINUX)
fi

# Every Linux header name that a file asks for and that neither the layer nor
# the list has is an empty file: r5_linux.h comes first and has it all.
for name in $(sed -n 's/^#include <\([^>]*\/[^>]*\)>.*/\1/p' \
		"$LAYER"/src/*.c "$PORTED"/src/*.c "${TESTS[@]}" "${LINUX_HEADERS[@]}" \
		$(find "$LAYER/include" "$PORTED/include" "$OUT/linux" -name '*.h') \
		| sort -u); do
	[ -e "$LAYER/include/$name" ] || [ -e "$PORTED/include/$name" ] \
		|| [ -e "$OUT/linux/$name" ] || [ -e "$OUT/linux/uapi/$name" ] \
		|| { mkdir -p "$OUT/names/$(dirname "$name")"; : > "$OUT/names/$name"; }
done

python3 "$ROOT/distro/gpu-firmware/make-table.py" \
	"$ROOT/scripts/linux-layer-test/firmware.tsv" "$OUT/r5_firmware_rows.h"

build()
{
	local out="$OUT/$1"
	shift
	mkdir -p "$out"
	local flags=(-std=gnu11 -g -O1 -MMD -Wall -Wno-unused-function
		-fno-strict-aliasing -fno-omit-frame-pointer "$@")
	local inc=(-nostdinc -isystem "$(gcc -print-file-name=include)"
		-I"$LAYER/include" -I"$PORTED/include" -I"$OUT/linux" -I"$OUT/linux/uapi" -I"$OUT/names"
		"${SHELL_INC[@]:1}"
		-include r5_linux.h)
	local file
	for file in "$LAYER"/src/*.c "$PORTED"/src/*.c \
			"${TESTS[@]}"; do
		case "$file" in
			"$SHARING"|"$MANAGED"|"$RANGES") [ -n "${LINUX_SRC:-}" ] || continue;;
		esac
		gcc "${flags[@]}" "${WITH[@]}" -Werror "${inc[@]}" -ffreestanding \
			$([ -z "${LINUX_SRC:-}" ] || linux_flags "$file") -c "$file" \
			-o "$out/$(basename "$file" .c).o" &
	done
	g++ -std=c++17 -g -O1 -Wall -Wextra -Werror -Wno-unused-function \
		-Wno-tsan \
		-fno-omit-frame-pointer "$@" "${SHELL_INC[@]}" -c \
		"$ROOT/scripts/linux-layer-test/shell.cpp" -o "$out/shell.o" &
	g++ -std=c++17 -g -O1 -Wall -Wextra -Werror "$@" -I"$OUT" -I"$LAYER/include" \
		-I"$ROOT/distro/graphics/headers/private/r5gpu" -c \
		"$LAYER/haiku/r5_firmware_list.cpp" -o "$out/r5_firmware_list.o" &
	for file in host host_card host_user host_mmap; do
		gcc "${flags[@]}" -Werror -I"$PORTED/include" -I"$LAYER/include" -c \
			"$ROOT/scripts/linux-layer-test/$file.c" -o "$out/$file.o" &
	done
	local job
	for job in $(jobs -p); do
		wait "$job"
	done
	g++ "$@" "$out"/*.o "${CLOCKS[@]}" -lpthread -o "$out/test"
}

# without the sanitizers: AMD's own code, that only calculates
CLOCKS=()
if [ -n "${LINUX_SRC:-}" ]; then
	amd_clocks "$OUT/clocks" gcc -O2
	python3 "$ROOT/scripts/linux-core.py" deps "$OUT/clocks" \
		--toolchain /usr/lib/gcc --toolchain /usr/include
	CLOCKS=("$OUT"/clocks/*.o)
fi
build plain -fsanitize=address,undefined -fno-sanitize-recover=undefined &
address=$!
build races -fsanitize=thread
wait "$address"
python3 "$ROOT/scripts/linux-core.py" deps "$OUT/plain" \
	--toolchain /usr/lib/gcc --toolchain /usr/include --toolchain "$OUT/names"

# At the same time: one watches the memory, the other the races.
SECONDS_LONG="${1:-5}"
REPEATS="${2:-0}"
# LIMIT=<seconds> for a PC that is busy with something else
LIMIT="${LIMIT:-$((SECONDS_LONG + 240 + (REPEATS > 0 ? 400 : 0)))}"
ran()
{
	"$@" && return
	local code=$?
	[ "$code" != 124 ] || echo "FAIL: not done after $LIMIT seconds"
	return "$code"
}
ran timeout "$LIMIT" "$OUT/plain/test" "$SECONDS_LONG" "$REPEATS" \
	> "$OUT/plain.txt" 2>&1 &
memory=$!
# TTM copies a whole buffer object and then empties the part that another thread
# may be changing at that moment (drm_vma_node_reset()).
echo race:ttm_buffer_object_transfer > "$OUT/known"
# A program reads its fence page while the shell writes it, and reads it again
# when the number on it changed.
echo race:page_point >> "$OUT/known"
result=0
export TSAN_OPTIONS="suppressions=$OUT/known"
ran timeout "$LIMIT" "$OUT/races/test" "$SECONDS_LONG" "$REPEATS" \
	> "$OUT/races.txt" 2>&1 || result=1
wait "$memory" || result=1
echo "== memory"; cat "$OUT/plain.txt"
echo "== races"; cat "$OUT/races.txt"
exit "$result"
