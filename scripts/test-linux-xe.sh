#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Starts Intel's own driver for its newer cards, unchanged, on the layer and on the
# made-up cards of scripts/linux-layer-test/xe_card.c, in a program on a Linux PC. It
# starts, does jobs and stops, and gives up cleanly when a part does not answer.
#
#	LINUX_SRC=<Linux 7.3.11> FIRMWARE=<folder> scripts/test-linux-xe.sh
#
# FIRMWARE has Intel's files (the folder xe of linux-firmware with lnl_*.bin and
# bmg_*.bin, and beside it i915 with dg2_*.bin); they are not in this repository, and
# nothing in the program runs them.
# In the run "programs" the driver is under R5's shell, and programs of all kinds use
# the card at the same time; some hang and some end in the middle. In "lost" the card
# goes while they use it. In "window" the processor sees a quarter of the card's memory,
# and that gets full. In "library" one program asks what Mesa asks, by the library
# that it has on R5 (distro/graphics/libdrm-r5). R5_SYSROOT=<folder> has the headers of
# libdrm, as for test-r5-i915.sh.
# CARDS="lunar a b" (Lunar Lake, Arc A, Arc B) says which cards, and ONLY=<name> which of the runs.
# WORK=<folder> keeps what was compiled. The next time a file is compiled again when
# it or its flags are different, or all of them with ALL=1, for another header.

set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LAYER="$ROOT/distro/graphics/linux-layer"
PORTED="$ROOT/distro/third_party/linux-layer"
FROM="$ROOT/scripts/linux-layer-test"
: "${LINUX_SRC:?}" "${FIRMWARE:?}"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
OBJECTS="${WORK:-$OUT}/objects"
mkdir -p "$OUT/linux" "$OUT/names" "$OBJECTS"

source "$ROOT/scripts/linux-layer-files.sh"
for driver in i915 amdgpu xe; do
	python3 "$ROOT/scripts/linux-core.py" headers "$LINUX_SRC" \
		"$(list_of "$driver")" "$OUT/linux"
done
core_tree xe
FILES=("$LAYER"/src/*.c "$PORTED"/src/*.c "${LINUX_FILES[@]}" "$LAYER"/drm/*.c
	"$LAYER/no_screen/r5_drm_no_screen.c" "${CORE_FILES[@]}" "$FROM/xe.c")

# a header that nobody has in this set is empty, as in the other tests; R5's files
# include some of xe's
for name in $(cat "${FILES[@]}" "$OUT"/core/drivers/gpu/drm/{xe,scheduler}/*.c "${LINUX_HEADERS[@]}" "${CORE_HEADERS[@]}" \
		$(find "$LAYER/include" "$PORTED/include" "$OUT/linux" -name '*.h') \
		| sed -n 's/^#[ \t]*include[ \t]*<\([^>]*\/[^>]*\)>.*/\1/p' | sort -u); do
	[ -e "$LAYER/include/$name" ] || [ -e "$PORTED/include/$name" ] \
		|| [ -e "$OUT/linux/$name" ] || [ -e "$OUT/linux/uapi/$name" ] \
		|| [ -e "$OUT/core/drivers/gpu/drm/xe/$name" ] \
		|| [ -e "$OUT/core/xe_generated/$name" ] \
		|| [ -e "$OUT/names/$name" ] \
		|| { mkdir -p "$OUT/names/$(dirname "$name")"; : > "$OUT/names/$name"; }
done
python3 "$ROOT/distro/gpu-firmware/make-table.py" "$ROOT/distro/gpu-firmware/firmware.tsv" \
	"$OUT/r5_firmware_rows.h"

# what C does not promise and Linux counts on (its own build has the flags for it)
# would be most of what "undefined" says
SANITIZE=(-fsanitize=address)
OPTIMIZE=-O1
if [ -n "${STACK:-}" ]; then
	# how much of its stack each thread needs, compiled as R5's driver is
	SANITIZE=(-mno-red-zone -fno-stack-protector)
	OPTIMIZE=-O2
fi
flags=(-std=gnu11 -g1 "$OPTIMIZE" -Wall -Wno-unused-function -fno-strict-aliasing
	-fno-strict-overflow -fno-delete-null-pointer-checks -fno-omit-frame-pointer "${SANITIZE[@]}")
inc=(-nostdinc -isystem "$(gcc -print-file-name=include)" -I"$LAYER/include"
	-I"$PORTED/include" -I"$OUT/linux" -I"$OUT/linux/uapi" -I"$OUT/names"
	-DR5_REGISTER_HOOKS -include r5_linux.h)
SHELL_INC=(-I"$ROOT/scripts/gpu-host" -I"$ROOT/distro/graphics/gpu-shell"
	-I"$ROOT/distro/graphics/headers/private/r5gpu" -I"$LAYER/xe")
LIBRARY="$ROOT/distro/graphics/libdrm-r5"
: "${R5_SYSROOT:=$HOME/r5os/r5-sysroot/include}"
LIBRARY_INC=(-I"$LIBRARY" -I"$OUT/library" -I"$R5_SYSROOT/libdrm" -idirafter "$R5_SYSROOT"
	-DR5_HOST_TEST -D_GNU_SOURCE)
# libdrm's own build gives this one
mkdir -p "$OUT/library"
echo '#define drm_public' > "$OUT/library/libdrm_macros.h"
objects=()

# compile <file> <object> <compiler and flags>, unless it was done before
compile()
{
	local file="$1" object="$2" sum
	shift 2
	objects+=("$object")
	sum="$({ echo "${*//"$OUT"/}"; cat "$file"; } | md5sum)"
	if [ -e "$object" ] && [ -z "${ALL:-}" ]; then
		[ -z "${SEED:-}" ] || [ -e "$object.sum" ] || echo "$sum" > "$object.sum"
		[ "$(cat "$object.sum" 2>/dev/null)" != "$sum" ] || return 0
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

for file in "${FILES[@]}"; do
	object="${file#"$OUT/core/drivers/gpu/drm/"}"
	object="${object#"$ROOT/"}"
	object="${object#"$LINUX_SRC/"}"
	object="$OBJECTS/$(echo "${object%.c}" | tr / _).o"
	extra=()
	[ "$file" != "$FROM/xe.c" ] || extra=("${SHELL_INC[@]}")
	# Linux wants a function of it inline, and -O1 does not do that
	[ "${file##*/}" != sched_rq.c ] || extra=(-O2)
	compile "$file" "$object" gcc "${flags[@]}" "${inc[@]}" -ffreestanding \
		$(linux_flags "$file") "${extra[@]}"
done
for file in host host_user host_mmap xe_card; do
	compile "$FROM/$file.c" "$OBJECTS/$file.o" gcc "${flags[@]}" \
		-I"$PORTED/include" -I"$LAYER/include"
done
compile "$FROM/xe_shell.cpp" "$OBJECTS/xe_shell.o" \
	g++ -std=c++17 -g1 -O1 -Wall -Wextra -Wno-unused-function \
	-fno-omit-frame-pointer "${SANITIZE[@]}" "${SHELL_INC[@]}"
compile "$FROM/xe_library.cpp" "$OBJECTS/xe_library.o" \
	g++ -std=c++17 -g1 -O1 -Wall -Wextra -Wno-unused-function \
	-fno-omit-frame-pointer "${SANITIZE[@]}" "${LIBRARY_INC[@]}" "${SHELL_INC[@]}"
for file in r5_translate r5_translate_i915 r5_translate_xe; do
	compile "$LIBRARY/$file.c" "$OBJECTS/library_$file.o" \
		gcc -std=c11 -g1 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare \
		-Wno-missing-field-initializers "${SANITIZE[@]}" "${LIBRARY_INC[@]}" \
		-I"$ROOT/distro/graphics/headers/private/r5gpu"
done
compile "$LAYER/haiku/r5_firmware_list.cpp" "$OBJECTS/r5_firmware_list.o" \
	g++ -std=c++17 -g1 -O1 "${SANITIZE[@]}" -I"$OUT" -I"$LAYER/include" \
	-I"$ROOT/distro/graphics/headers/private/r5gpu"
wait
for object in "${objects[@]}"; do
	[ -e "$object" ] || { echo "not compiled: $object"; exit 1; }
done
g++ "${SANITIZE[@]}" "${objects[@]}" -lpthread -o "$OUT/test"
echo "${#objects[@]} files"

# all at the same time: the whole of it, a computer that goes off, and cards of which
# a part does not answer
run() {
	env CARD="${1%%-*}" "$2" ASAN_OPTIONS="${ASAN_OPTIONS:+$ASAN_OPTIONS:}handle_abort=1" \
		timeout -s ABRT -k 5 "${LIMIT:-240}" "$OUT/test" 5 > "$OUT/$1.txt" 2>&1
	echo "exit $?" >> "$OUT/$1.txt"
}
kinds=()
for card in ${CARDS:-lunar a b}; do
	for how in all:RUN=1 rest:REST=1 programs:PROGRAMS=1 lost:PROGRAMS=2 library:PROGRAMS=3 window:PROGRAMS=4 no-start:BROKEN=1 no-answer:BROKEN=2 no-engine:BROKEN=3; do
		# only the cards with memory of their own have a window on it
		[ "$card-$how" != lunar-window:PROGRAMS=4 ] || continue
		[ -z "${ONLY:-}" ] || [ "$ONLY" = "${how%%:*}" ] || continue
		kinds+=("$card-${how%%:*}")
		run "$card-${how%%:*}" "${how#*:}" &
	done
done
wait
failed=0
for kind in "${kinds[@]}"; do
	echo "===== $kind"
	cat "$OUT/$kind.txt"
	tail -1 "$OUT/$kind.txt" | grep -q "^exit 0$" || failed=1
done
exit $failed
