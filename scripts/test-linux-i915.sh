#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Runs Intel's driver i915 on this PC, unchanged and on made-up cards, under R5's
# shell. Programs render nothing but let the card count: they make buffers, give jobs,
# share, hang and end. What only a real card can show is not seen here.
# "comet" is scripts/linux-layer-test/intel_card.c. "alder" and "meteor", where a small
# processor gives the engines their work, are xe_card_i915.c in that folder.
# Runs in WSL or Linux, in a folder of its own. It needs Linux's source, and for alder
# and meteor Intel's own files (adlp_*, tgl_* and mtl_*.bin), which nothing here runs:
#   LINUX_SRC=<Linux 7.3.11> FIRMWARE=<folder> scripts/test-linux-i915.sh \
#	[seconds, default 5]
# CARDS="comet alder" says which cards; without FIRMWARE it is only comet.
# CORE=i915_screen is i915 with its screen code, and a made-up panel
# (scripts/linux-layer-test/intel_card_screen.c). Only comet has that panel.
# KINDS="memory" or "races" runs only one of the two. KEEP=<folder> only builds, and
# leaves the programs there. WORK=<folder> keeps what was compiled, as in
# test-linux-xe.sh, and ALL=1 compiles all of it again.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LAYER="$ROOT/distro/graphics/linux-layer"
PORTED="$ROOT/distro/third_party/linux-layer"
FROM="$ROOT/scripts/linux-layer-test"
SHELL_INC=(-I"$ROOT/scripts/gpu-host" -I"$ROOT/distro/graphics/gpu-shell"
	-I"$ROOT/distro/graphics/headers/private/r5gpu"
	-I"$ROOT/distro/graphics/gpu-driver")
: "${LINUX_SRC:?}"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
mkdir -p "$OUT/linux" "$OUT/names"

source "$ROOT/scripts/linux-layer-files.sh"
CORE="${CORE:-i915}"
# the two kinds of i915 have other flags, so each keeps its own objects
OBJECTS="${WORK:-$OUT}/objects"
[ "$CORE" = i915 ] || { OBJECTS="$OBJECTS-screen" CARDS=comet; }
CARDS="${CARDS:-comet${FIRMWARE:+ alder meteor}}"
mkdir -p "$OBJECTS"
CARD_FLAGS=()
NO_SCREEN=("$LAYER"/no_screen/*.c)
[ "$CORE" = i915 ] || { CARD_FLAGS=(-DR5_I915_SCREEN) NO_SCREEN=()
	# R5's part of the screens is written for amdgpu's list too
	python3 "$ROOT/scripts/linux-core.py" headers "$LINUX_SRC" \
		"$(list_of amdgpu)" "$OUT/linux"; }
python3 "$ROOT/scripts/linux-core.py" headers "$LINUX_SRC" "$(list_of "$CORE")" \
	"$OUT/linux"
core_tree "$CORE"
cp "$FROM/i915_look.c" "$OUT/core/drivers/gpu/drm/i915/"
FILES=("$LAYER"/src/*.c "$PORTED"/src/*.c "${LINUX_FILES[@]}"
	"$LAYER"/drm/*.c "${NO_SCREEN[@]}" "${CORE_FILES[@]}"
	"$OUT/core/drivers/gpu/drm/i915/i915_look.c" "$FROM/i915.c")

# the names of Linux's headers, as in scripts/test-linux-layer.sh
for name in $(sed -n 's/^#[ \t]*include[ \t]*<\([^>]*\/[^>]*\)>.*/\1/p' \
		"${FILES[@]}" "$OUT"/core/drivers/gpu/drm/i915/{,gem/}*.c \
		"${LINUX_HEADERS[@]}" "${CORE_HEADERS[@]}" \
		$(find "$LAYER/include" "$PORTED/include" "$OUT/linux" -name '*.h') \
		| sort -u); do
	[ -e "$LAYER/include/$name" ] || [ -e "$PORTED/include/$name" ] \
		|| [ -e "$OUT/linux/$name" ] || [ -e "$OUT/linux/uapi/$name" ] \
		|| { mkdir -p "$OUT/names/$(dirname "$name")"; : > "$OUT/names/$name"; }
done

python3 "$ROOT/distro/gpu-firmware/make-table.py" "$ROOT/distro/gpu-firmware/firmware.tsv" \
	"$OUT/r5_firmware_rows.h"

# compile <file> <object> <compiler and flags>, unless it was done before
compile()
{
	local file="$1" object="$2" sum
	shift 2
	sum="$({ echo "${*//"$OUT"/}"; cat "$file"; } | md5sum)"
	if [ -e "$object" ] && [ -z "${ALL:-}" ] \
			&& [ "$(cat "$object.sum" 2>/dev/null)" = "$sum" ]; then
		return 0
	fi
	while [ "$(jobs -rp | wc -l)" -ge "${JOBS:-6}" ]; do
		wait -n || true
	done
	{ if "$@" -c "$file" -o "$object"; then
			echo "$sum" > "$object.sum"
		else
			rm -f "$object"
		fi
	} &
}

# build <kind> <flags>: every object of a kind in a folder of its own, and a program
# for each of the two made-up cards
build()
{
	local out="$OBJECTS/$1" kind="$1" file object
	local objects=() small=()
	shift
	mkdir -p "$out"
	local flags=(-std=gnu11 -g -O1 -MMD -Wall -Wno-unused-function
		-fno-strict-aliasing -fno-omit-frame-pointer "$@")
	local inc=(-nostdinc -isystem "$(gcc -print-file-name=include)"
		-I"$LAYER/include" -I"$PORTED/include" -I"$OUT/linux"
		-I"$OUT/linux/uapi" -I"$OUT/names" -DR5_REGISTER_HOOKS
		-include r5_linux.h)
	for file in "${FILES[@]}"; do
		object="${file#"$OUT/core/drivers/gpu/drm/"}"
		object="${object#"$ROOT/"}"
		object="${object#"$LINUX_SRC/"}"
		object="$out/$(echo "${object%.c}" | tr / _).o"
		objects+=("$object")
		compile "$file" "$object" gcc "${flags[@]}" -Werror "${inc[@]}" \
			-ffreestanding $(linux_flags "$file") $([ "$file" != "$FROM/i915.c" ] \
				|| echo "${SHELL_INC[@]:1}" -I"$LAYER/i915" -I"$LAYER/screen" \
					"${CARD_FLAGS[@]}")
	done
	# other files are a part of these, so they are always compiled
	rm -f "$out"/{i915_shell,intel_card,small_card}.o
	compile "$FROM/i915_shell.cpp" "$out/i915_shell.o" \
		g++ -std=c++17 -g -O1 -Wall -Wextra \
		-Werror -Wno-unused-function -Wno-tsan -fno-omit-frame-pointer "$@" \
		"${SHELL_INC[@]}" "${CARD_FLAGS[@]}"
	objects+=("$out/i915_shell.o")
	for file in host host_user host_mmap; do
		compile "$FROM/$file.c" "$out/$file.o" gcc "${flags[@]}" -Werror \
			-I"$PORTED/include" -I"$LAYER/include" "${CARD_FLAGS[@]}"
		objects+=("$out/$file.o")
	done
	compile "$FROM/intel_card.c" "$out/intel_card.o" gcc "${flags[@]}" -Werror \
		-I"$PORTED/include" -I"$LAYER/include" "${CARD_FLAGS[@]}"
	compile "$FROM/xe_card.c" "$out/small_card.o" gcc "${flags[@]}" -Werror \
		-DI915_CARD -I"$PORTED/include" -I"$LAYER/include"
	compile "$LAYER/haiku/r5_firmware_list.cpp" "$out/firmware_list.o" \
		g++ -std=c++17 -g -O1 "$@" -I"$OUT" -I"$LAYER/include" \
		-I"$ROOT/distro/graphics/headers/private/r5gpu"
	wait
	small=("$out/small_card.o" "$out/firmware_list.o")
	for object in "${objects[@]}" "$out/intel_card.o" "${small[@]}"; do
		[ -e "$object" ] || { echo "not compiled: $object"; exit 1; }
	done
	g++ "$@" "${objects[@]}" "$out/intel_card.o" -lpthread -o "$OUT/$kind"
	[ "$CORE" != i915 ] || g++ "$@" "${objects[@]}" "${small[@]}" -lpthread \
		-o "$OUT/$kind-small"
	echo "${#objects[@]} files"
}

SECONDS_LONG="${1:-5}"
result=0
for kind in ${KINDS:-memory races}; do
	case "$kind" in
		# i915 calls the 32 bits of its flags a "long" for set_bit(), as Linux's x86
		# allows, and names the first member of a struct that may not be there
		memory) build "$kind" -fsanitize=address,undefined \
			-fno-sanitize-recover=undefined -fno-sanitize=alignment,null;;
		races) build "$kind" -fsanitize=thread;;
	esac
done
kind="${KINDS:-memory}"
# what was kept names files that are gone
if [ -z "${WORK:-}" ] || [ -n "${ALL:-}" ]; then
	python3 "$ROOT/scripts/linux-core.py" deps "$OBJECTS/${kind%% *}" \
		--toolchain /usr/lib/gcc --toolchain /usr/include --toolchain "$OUT/names"
fi
[ -z "${KEEP:-}" ] || { rm -rf "$KEEP"; mkdir -p "$KEEP"
	for kind in ${KINDS:-memory races}; do cp "$OUT/$kind"* "$KEEP"; done
	exit 0; }
for card in $CARDS; do
	for kind in ${KINDS:-memory races}; do
		program="$OUT/$kind"
		[ "$card" = comet ] || program="$program-small"
		# races.py says which of the races count
		CARD="$card" TSAN_OPTIONS="exitcode=0" timeout $((SECONDS_LONG * 4 + 420)) \
			"$program" "$SECONDS_LONG" > "$OUT/$card-$kind.txt" 2>&1 &
		eval "job_$kind=$!"
	done
	for kind in ${KINDS:-memory races}; do
		name="job_$kind"
		text="$OUT/$card-$kind.txt"
		wait "${!name}" || result=1
		echo "== $card $kind"
		if [ "$kind" = races ]; then
			grep -E '^(shell|i915|linux layer|FAIL)' "$text" || true
			python3 "$FROM/races.py" "$text" || result=1
		else
			cat "$text"
		fi
		grep -q '^linux layer: passed' "$text" || result=1
	done
done
exit "$result"
