#!/bin/bash
set -eu
ROOT=/home/nickr/r5os
LIBDRM=$ROOT/src-third/libdrm-2.4.134
MESA=$ROOT/mesa-build/mesa-26.3.2
MESON=$ROOT/mesa-build/meson-1.7.0/meson.py
WIN="$(cd "$(dirname "$0")/.." && pwd)"
export PATH="$ROOT/mesa-build:$PATH"
if [[ ! -f $LIBDRM/build-host/build.ninja ]]; then
	rm -rf "$LIBDRM/build-host"
	python3 "$MESON" setup "$LIBDRM/build-host" "$LIBDRM" \
		-Dintel=disabled -Dradeon=disabled -Damdgpu=enabled \
		-Dnouveau=disabled -Dvmwgfx=disabled -Dfreedreno=disabled \
		-Dvc4=disabled -Detnaviv=disabled -Dtests=false \
		-Dman-pages=disabled -Dcairo-tests=disabled \
		-Dc_args=-DR5_HOST_TEST
fi
# Always: ninja rebuilds only what changed, so a libdrm patch applied after
# the first build reaches the objects. The link of libdrm.so fails on the
# host (r5_host_ioctl, r5_area_address); the objects are what this needs.
ninja -C "$LIBDRM/build-host" || true
INC=(
	-I"$MESA/src" -I"$MESA/src/amd/common" -I"$MESA/include"
	-I"$LIBDRM" -I"$LIBDRM/amdgpu" -I"$LIBDRM/include" -I"$LIBDRM/include/drm"
	-I"$LIBDRM/build-host"
	# Mesa 26: ac_gpu_info.h reaches util/format/u_format_gen.h, which
	# build-radv.sh generates. Run that first.
	-I"$MESA/build-radv/src"
)
gcc -std=c11 -O2 -DHAVE_ENDIAN_H -D_GNU_SOURCE -DR5_HOST_TEST "${INC[@]}" \
	-c -o /tmp/ac_linux_drm.o "$MESA/src/amd/common/ac_linux_drm.c"
gcc -std=c11 -O2 -DHAVE_ENDIAN_H -D_GNU_SOURCE "${INC[@]}" \
	-c -o /tmp/test-ac-drm.o "$WIN/scripts/test-ac-drm.c"
gcc -std=c11 -O2 -DR5_HOST_TEST -D_GNU_SOURCE \
	-I"$WIN/distro/graphics/headers/private/r5gpu" \
	-I"$WIN/distro/graphics/libdrm-r5" \
	"${INC[@]}" \
	-c -o /tmp/r5_translate.o "$WIN/distro/graphics/libdrm-r5/r5_translate.c"
gcc -std=c11 -O2 -DR5_HOST_TEST -D_GNU_SOURCE \
	-I"$WIN/distro/graphics/headers/private/r5gpu" \
	-I"$WIN/distro/graphics/libdrm-r5" \
	"${INC[@]}" \
	-c -o /tmp/r5_translate_i915.o "$WIN/distro/graphics/libdrm-r5/r5_translate_i915.c"
gcc -std=c11 -O2 -DR5_HOST_TEST -D_GNU_SOURCE \
	-I"$WIN/distro/graphics/headers/private/r5gpu" \
	-I"$WIN/distro/graphics/libdrm-r5" \
	"${INC[@]}" \
	-c -o /tmp/r5_translate_xe.o "$WIN/distro/graphics/libdrm-r5/r5_translate_xe.c"
gcc -std=c11 -O2 -DR5_HOST_TEST -D_GNU_SOURCE \
	-I"$WIN/distro/graphics/headers/private/r5gpu" \
	-I"$WIN/distro/graphics/src/add-ons/accelerants/radeon_hd/common" \
	-I"$WIN/distro/graphics/libdrm-r5" \
	"${INC[@]}" \
	-c -o /tmp/test-r5-libdrm.o "$WIN/scripts/test-r5-libdrm.c"
gcc -o /tmp/test-ac-drm \
	/tmp/ac_linux_drm.o /tmp/test-ac-drm.o /tmp/test-r5-libdrm.o \
	/tmp/r5_translate.o /tmp/r5_translate_i915.o /tmp/r5_translate_xe.o \
	"$LIBDRM"/build-host/amdgpu/libdrm_amdgpu.so.1.134.0.p/*.o \
	-lpthread -lm
# A driver without the table of rings, one with only ring 0, one with a video
# ring, one with a video ring that takes no jobs, and a video ring of the oldest
# (4) and of the newest engine (5). The library reads the table once, so each has
# its own run.
for rings in 0 1 2 3 4 5; do
	R5_TEST_RINGS=$rings /tmp/test-ac-drm
done
