#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Starts AMD's own driver, unchanged, on the layer and on the made-up card of
# scripts/linux-layer-test/amd_card.c, in a program on a Linux PC. It shows what
# the driver does up to where a real card has to answer by itself.
#
#	LINUX_SRC=<Linux 7.3.11> VFCT=<file> FIRMWARE=<folder> \
#		scripts/test-linux-amdgpu.sh
#
# VFCT is the ACPI table with the video BIOS of a computer with such a card, and
# FIRMWARE has AMD's files. Neither is in this repository. The card can be of
# another kind too (amd_kinds.c); it then has the same video BIOS with other tables.
# WORK=<folder> keeps what was compiled. The next time a file is compiled again when
# it or its flags are different, or all of them with ALL=1, for another header.

set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LAYER="$ROOT/distro/graphics/linux-layer"
PORTED="$ROOT/distro/third_party/linux-layer"
FROM="$ROOT/scripts/linux-layer-test"
: "${LINUX_SRC:?}" "${VFCT:?}" "${FIRMWARE:?}"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
OBJECTS="${WORK:-$OUT}/objects"
mkdir -p "$OUT/linux" "$OUT/names" "$OBJECTS"

source "$ROOT/scripts/linux-layer-files.sh"
for driver in i915 amdgpu; do
	python3 "$ROOT/scripts/linux-core.py" headers "$LINUX_SRC" \
		"$(list_of "$driver")" "$OUT/linux"
done
core_tree amdgpu
FILES=("$LAYER"/src/*.c "$PORTED"/src/*.c "${LINUX_FILES[@]}" "$LAYER"/drm/*.c
	"${CORE_FILES[@]}" "$FROM/amdgpu.c" "$FROM/amdgpu_video.c" "$FROM/amd_program.c"
	"$FROM/amd_debugger.c" "$FROM/amd_link.c")

# a header that nobody has in this set is empty, as in the other tests
for name in $(cat "${FILES[@]}" "$OUT"/core/drivers/gpu/drm/scheduler/*.c "${LINUX_HEADERS[@]}" "${CORE_HEADERS[@]}" \
		$(find "$LAYER/include" "$PORTED/include" "$OUT/linux" -name '*.h') \
		| sed -n 's/^#[ \t]*include[ \t]*<\([^>]*\/[^>]*\)>.*/\1/p' | sort -u); do
	[ -e "$LAYER/include/$name" ] || [ -e "$PORTED/include/$name" ] \
		|| [ -e "$OUT/linux/$name" ] || [ -e "$OUT/linux/uapi/$name" ] \
		|| [ -e "$OUT/core/drivers/gpu/drm/amd/display/dc/$name" ] \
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
SHELL_INC=(-I"$ROOT/distro/graphics/gpu-shell"
	-I"$ROOT/distro/graphics/headers/private/r5gpu" -I"$LAYER/amdgpu")
objects=()

# compile <file> <object> <compiler and flags>, unless it was done before
compile()
{
	local file="$1" object="$2" sum
	shift 2
	objects+=("$object")
	# the headers of the test change together with it, those of Linux do not
	sum="$({ echo "${*//"$OUT"/}"; cat "$file"
		case "$file" in "$FROM"/*) cat "$FROM"/*.h;; esac; } | md5sum)"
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
	case "$file" in "$FROM"/amd*) extra=("${SHELL_INC[@]}");; esac
	# these look inside amdgpu
	case "${file##*/}" in amd_debugger.c|amd_link.c) extra+=($(linux_flags \
		"$OUT/core/drivers/gpu/drm/amd/amdgpu/r5_amdgpu.c"));; esac
	# Linux wants a function of it inline, and -O1 does not do that
	[ "${file##*/}" != sched_rq.c ] || extra=(-O2)
	compile "$file" "$object" gcc "${flags[@]}" "${inc[@]}" -ffreestanding \
		$(linux_flags "$file") "${extra[@]}"
done
for file in host host_user host_mmap amd_card amd_kinds amd_bios amd_bios_old \
		amd_verde amd_bonaire amd_polaris amd_navi10 amd_navi21 amd_navi31 \
		amd_strix amd_navi48; do
	compile "$FROM/$file.c" "$OBJECTS/$file.o" gcc "${flags[@]}" \
		-I"$PORTED/include" -I"$LAYER/include" \
		-idirafter "$OUT/core/drivers/gpu/drm/amd/include"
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

# eight starts at the same time: all of it, without the screens, a computer that goes
# off, a card that fails near the end of its start, programs that decode video, and
# the same on a card without that engine and without its firmware, and a card whose
# ring that copies does no job
cat > "$OUT/known" <<END
leak:amdgpu_dm_create_i2c
leak:amdgpu_ras_register_ras_block
leak:amdgpu_fence_driver_init_ring
leak:drm_sched_init
leak:smu_early_init
leak:amdgpu_cgs_create_device
leak:smu_v14_0_init_smc_tables
leak:smu7_register_irq_handlers
END
# amdgpu gives up before a file that is missing, and keeps the ones it has read
{ cat "$OUT/known"; echo leak:amdgpu_ucode_request
	echo leak:amdgpu_gfx_rlc_init_microcode; } > "$OUT/known-no-file"
# what only these kinds of cards forget
for name in vega10 vega10-rest; do
	{ cat "$OUT/known"; echo leak:smu9_register_irq_handlers; } > "$OUT/known-$name"
done
for name in strix strix-rest; do
	{ cat "$OUT/known"; echo leak:amdgpu_irq_add_domain; } > "$OUT/known-$name"
done
run() {
	local known="$OUT/known-$1"
	[ -e "$known" ] || known="$OUT/known"
	env $2 LSAN_OPTIONS="suppressions=$known" timeout "${LIMIT:-60}" "$OUT/test" > "$OUT/$1.txt" 2>&1
	echo "exit $?" >> "$OUT/$1.txt"
}
run all RUN=1 & run no-screen SCREEN=0 & run rest REST=1 & run broken BROKEN=1 &
run video VIDEO=1 & run no-engine VIDEO=2 & run no-file VIDEO=3 &
run no-copies NO_COPIES=1 &
wait
# the other kinds of cards: each has its own registers, firmware and video BIOS
run raven KIND=raven & run navi21 KIND=navi21 &
run navi31 KIND=navi31 & run navi48 KIND=navi48 &
wait
run navi21-rest "KIND=navi21 REST=1" & run navi31-rest "KIND=navi31 REST=1" &
run navi48-rest "KIND=navi48 REST=1" & run raven-rest "KIND=raven REST=1" &
wait
run bonaire KIND=bonaire & run bonaire-rest "KIND=bonaire REST=1" &
run polaris KIND=polaris & run polaris-rest "KIND=polaris REST=1" &
# two rings that copy, where Linux runs into a NULL pointer
run bonaire-no-copies "KIND=bonaire NO_COPIES=1" &
wait
run verde KIND=verde & run vega10 KIND=vega10 &
run navi10 KIND=navi10 & run strix KIND=strix &
wait
run verde-rest "KIND=verde REST=1" & run vega10-rest "KIND=vega10 REST=1" &
run navi10-rest "KIND=navi10 REST=1" & run strix-rest "KIND=strix REST=1" &
wait
# the computer sleeps, with the power off (S3) and on (S0ix)
for kind in renoir raven navi21 navi31 navi48 bonaire polaris; do
	[ "$kind" = renoir ] && which="" || which="KIND=$kind"
	run "$kind-s3" "$which SLEEP=1" & run "$kind-s0ix" "$which SLEEP=2" &
	[ "$kind" != navi21 ] && [ "$kind" != navi48 ] || wait
done
wait
failed=0
for kind in all no-screen rest broken video no-engine no-file no-copies raven navi21 navi31 navi48 \
		raven-rest navi21-rest navi31-rest navi48-rest bonaire bonaire-rest polaris \
		polaris-rest bonaire-no-copies verde verde-rest vega10 vega10-rest navi10 \
		navi10-rest strix strix-rest \
		{renoir,raven,navi21,navi31,navi48,bonaire,polaris}-{s3,s0ix}; do
	echo "===== $kind"
	cat "$OUT/$kind.txt"
	tail -1 "$OUT/$kind.txt" | grep -q "^exit 0$" || failed=1
done
exit $failed
