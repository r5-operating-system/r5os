#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Tests R5's part of the screens (distro/graphics/linux-layer/screen) on this PC:
# Linux's own DRM, unchanged, with a made-up card that has two pipes and three
# sockets (scripts/linux-layer-test/screen_card.c). No code of AMD is in it, and
# what a card does with a mode is not seen here.
# Runs in WSL or Linux, in a folder of its own. It needs Linux's source:
#   LINUX_SRC=<Linux 7.3.11> scripts/test-linux-screen.sh [seconds, default 5]
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LAYER="$ROOT/distro/graphics/linux-layer"
PORTED="$ROOT/distro/third_party/linux-layer"
FROM="$ROOT/scripts/linux-layer-test"
: "${LINUX_SRC:?}"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
mkdir "$OUT/linux" "$OUT/names"

source "$ROOT/scripts/linux-layer-files.sh"
for driver in i915 amdgpu; do
	python3 "$ROOT/scripts/linux-core.py" headers "$LINUX_SRC" \
		"$(list_of "$driver")" "$OUT/linux"
done
core_tree amdgpu
# what amdgpu shares with other drivers; the scheduler is for its jobs
mapfile -t CORE_FILES < <(printf '%s\n' "${CORE_FILES[@]}" | grep -v \
	-e /drm/amd/ -e /scheduler/ -e /r5_sched_main.c)
FILES=("$LAYER"/src/*.c "$PORTED"/src/*.c "${LINUX_FILES[@]}" "$LAYER"/drm/*.c
	"${CORE_FILES[@]}" "$FROM/screen_card.c")

# the names of Linux's headers, as in scripts/test-linux-layer.sh
for name in $(sed -n 's/^#[ \t]*include[ \t]*<\([^>]*\/[^>]*\)>.*/\1/p' \
		"${FILES[@]}" "${LINUX_HEADERS[@]}" "${CORE_HEADERS[@]}" \
		$(find "$LAYER/include" "$PORTED/include" "$OUT/linux" -name '*.h') \
		| sort -u); do
	[ -e "$LAYER/include/$name" ] || [ -e "$PORTED/include/$name" ] \
		|| [ -e "$OUT/linux/$name" ] || [ -e "$OUT/linux/uapi/$name" ] \
		|| { mkdir -p "$OUT/names/$(dirname "$name")"; : > "$OUT/names/$name"; }
done

python3 "$ROOT/distro/gpu-firmware/make-table.py" "$FROM/firmware.tsv" \
	"$OUT/r5_firmware_rows.h"

# build <kind> <flags>: every object of a kind in a folder of its own
build()
{
	local out="$OUT/$1" file object objects=()
	shift
	mkdir -p "$out"
	local flags=(-std=gnu11 -g -O1 -MMD -Wall -Wno-unused-function
		-fno-strict-aliasing -fno-omit-frame-pointer "$@")
	local inc=(-nostdinc -isystem "$(gcc -print-file-name=include)"
		-I"$LAYER/include" -I"$PORTED/include" -I"$OUT/linux"
		-I"$OUT/linux/uapi" -I"$OUT/names" -include r5_linux.h)
	for file in "${FILES[@]}"; do
		object="${file#"$OUT/core/drivers/gpu/drm/"}"
		object="${object#"$ROOT/"}"
		object="${object#"$LINUX_SRC/"}"
		object="$out/$(echo "${object%.c}" | tr / _).o"
		objects+=("$object")
		while [ "$(jobs -rp | wc -l)" -ge "$(nproc)" ]; do
			wait -n || true
		done
		gcc "${flags[@]}" -Werror "${inc[@]}" -ffreestanding \
			$(linux_flags "$file") $([ "$file" != "$FROM/screen_card.c" ] \
				|| echo -I"$LAYER/screen" -I"$LAYER/core" -I"$ROOT/distro/graphics/gpu-shell" \
					-I"$ROOT/distro/graphics/headers/private/r5gpu") \
			-c "$file" -o "$object" &
	done
	objects+=("$out/r5_firmware_list.o")
	g++ -std=c++17 -g -O1 -Wall -Wextra -Werror "$@" -I"$OUT" -I"$LAYER/include" \
		-I"$ROOT/distro/graphics/headers/private/r5gpu" -c \
		"$LAYER/haiku/r5_firmware_list.cpp" -o "$out/r5_firmware_list.o" &
	for file in host host_card host_user host_mmap; do
		objects+=("$out/$file.o")
		gcc "${flags[@]}" -Werror -I"$PORTED/include" -I"$LAYER/include" -c \
			"$FROM/$file.c" -o "$out/$file.o" &
	done
	wait
	# the compiler leaves no object after an error
	for object in "${objects[@]}"; do
		[ -e "$object" ] || return 1
	done
	g++ "$@" "${objects[@]}" -lpthread -o "$out/test"
}

build memory -fsanitize=address,undefined -fno-sanitize-recover=undefined \
	-fno-sanitize=alignment,null
build races -fsanitize=thread
python3 "$ROOT/scripts/linux-core.py" deps "$OUT/memory" \
	--toolchain /usr/lib/gcc --toolchain /usr/include --toolchain "$OUT/names"

result=0
SECONDS_LONG="${1:-5}"
LIMIT=$((SECONDS_LONG * 4 + 240))
timeout "$LIMIT" "$OUT/memory/test" "$SECONDS_LONG" \
	> "$OUT/memory.txt" 2>&1 &
memory=$!
# Linux reads the length of a frame while a new mode writes it, and counts again
printf 'race:%s\n' drm_calc_timestamping_constants \
	__drm_atomic_helper_crtc_duplicate_state > "$OUT/known"
# This one looks at a counter before it takes the lock, only for a warning. "top": what
# it calls is still checked.
echo race_top:drm_gem_object_handle_put_unlocked >> "$OUT/known"
TSAN_OPTIONS="suppressions=$OUT/known" timeout "$LIMIT" "$OUT/races/test" "$SECONDS_LONG" \
	> "$OUT/races.txt" 2>&1 || { echo "races: ended with $?" >> "$OUT/races.txt"; result=1; }
wait "$memory" || result=1
for kind in memory races; do
	echo "== $kind"; tail -n "${LINES_OUT:-80}" "$OUT/$kind.txt"
done
exit "$result"
