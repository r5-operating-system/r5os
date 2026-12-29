#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Runs Intel's driver i915 on this PC, unchanged and on a made-up card
# (scripts/linux-layer-test/intel_card.c), under R5's shell. Programs draw nothing
# but let the card count: they make buffers, give jobs, share, hang and end.
# What only a real card can show is not seen here.
# Runs in WSL or Linux, in a folder of its own. It needs Linux's source:
#   LINUX_SRC=<Linux 7.3.11> scripts/test-linux-i915.sh [seconds, default 5]
# CORE=i915_screen is i915 with its screen code, and a made-up panel
# (scripts/linux-layer-test/intel_card_screen.c); all else is the same then.
# KINDS="memory" or "races" runs only one of the two. KEEP=<folder> only builds, and
# leaves the programs there.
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
mkdir "$OUT/linux" "$OUT/names"

source "$ROOT/scripts/linux-layer-files.sh"
CORE="${CORE:-i915}"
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

# build <kind> <flags>: every object of a kind in a folder of its own
build()
{
	local out="$OUT/$1" file object count=0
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
		while [ "$(jobs -rp | wc -l)" -ge "$(nproc)" ]; do
			wait -n || { failed=1; }
		done
		gcc "${flags[@]}" -Werror "${inc[@]}" -ffreestanding \
			$(linux_flags "$file") $([ "$file" != "$FROM/i915.c" ] \
				|| echo "${SHELL_INC[@]:1}" -I"$LAYER/i915" -I"$LAYER/screen" \
					"${CARD_FLAGS[@]}") \
			-c "$file" -o "$object" &
		count=$((count + 1))
	done
	g++ -std=c++17 -g -O1 -Wall -Wextra \
		-Werror -Wno-unused-function -Wno-tsan -fno-omit-frame-pointer "$@" \
		"${SHELL_INC[@]}" "${CARD_FLAGS[@]}" -c "$FROM/i915_shell.cpp" -o "$out/i915_shell.o" &
	for file in host host_user host_mmap intel_card; do
		gcc "${flags[@]}" -Werror -I"$PORTED/include" -I"$LAYER/include" \
			"${CARD_FLAGS[@]}" -c "$FROM/$file.c" -o "$out/$file.o" &
	done
	wait
	g++ "$@" "$out"/*.o -lpthread -o "$out/test"
	echo "$count files of C"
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
python3 "$ROOT/scripts/linux-core.py" deps "$OUT/${kind%% *}" \
	--toolchain /usr/lib/gcc --toolchain /usr/include --toolchain "$OUT/names"
[ -z "${KEEP:-}" ] || { rm -rf "$KEEP"; mkdir -p "$KEEP"
	for kind in ${KINDS:-memory races}; do cp "$OUT/$kind/test" "$KEEP/$kind"; done
	exit 0; }
for kind in ${KINDS:-memory races}; do
	# races.py says which of the races count
	TSAN_OPTIONS="exitcode=0" timeout $((SECONDS_LONG * 4 + 420)) \
		"$OUT/$kind/test" "$SECONDS_LONG" > "$OUT/$kind.txt" 2>&1 &
	eval "job_$kind=$!"
done
for kind in ${KINDS:-memory races}; do
	name="job_$kind"
	wait "${!name}" || result=1
	echo "== $kind"
	if [ "$kind" = races ]; then
		grep -E '^(shell|i915|linux layer|FAIL)' "$OUT/$kind.txt" || true
		python3 "$FROM/races.py" "$OUT/$kind.txt" || result=1
	else
		cat "$OUT/$kind.txt"
	fi
	grep -q '^linux layer: passed' "$OUT/$kind.txt" || result=1
done
exit "$result"
