# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Which files of Linux scripts/test-linux-layer.sh and
# scripts/check-linux-layer-haiku.sh build with the layer, and how. They read
# this file with "source", with ROOT, LAYER, OUT and LINUX_SRC set.

TAKEN="$ROOT/docs/design/gpu-linux-core/i915-7.3.11.tsv"
# taken <part>: those files of the list
taken()
{
	tr -d '\r' < "$TAKEN" | awk -F'\t' -v part="$1" -v root="$LINUX_SRC/" \
		'$1 == "take" && $2 == part { print root $5 }'
}

mapfile -t LINUX_FILES < <(taken shared)
mapfile -t LINUX_HEADERS < <(taken header)

I915="$LINUX_SRC/drivers/gpu/drm/i915"

# core_tree: only the listed files of i915, in their own folders under OUT/core,
# with R5's files in the place of the GPL ones. "#include" with a file's own
# folder first can then not find Linux's.
core_tree()
{
	local name i915="$OUT/core/drivers/gpu/drm/i915"
	python3 "$ROOT/scripts/linux-core.py" tree "$LINUX_SRC" "$TAKEN" \
		"$OUT/core" > /dev/null
	mkdir -p "$OUT/core/drivers/platform/x86"
	for name in i915_trace.h intel_uncore_trace.h \
			../../../platform/x86/intel_ips.h; do
		[ ! -e "$i915/$name" ] || { echo "listed: $name" >&2; return 1; }
		cp "$LAYER/i915/$(basename "$name")" "$i915/$name"
	done
	mapfile -t CORE_FILES < <(taken core | sed "s#^$LINUX_SRC/#$OUT/core/#")
	mapfile -t CORE_HEADERS < <(find "$OUT/core/drivers" -name '*.h')
}

# core_includes <file of i915>: the headers that it uses and does not ask for,
# because it counts on another header for them. Found by the compiler with R5's
# i915_trace.h: the file uses a name, and this is the listed header that has it.
core_includes()
{
	case "$1" in
		gem/i915_gem_shrinker.c|gt/gen6_ppgtt.c|gt/gen8_ppgtt.c \
				|gt/intel_gtt.c|gt/intel_ppgtt.c)
			# struct drm_i915_private, GRAPHICS_VER(), HAS_LMEM()
			echo -include i915_drv.h;;
	esac
}

# linux_flags <file>: what else the compiler needs for it
linux_flags()
{
	case "$1" in
		"$OUT"/core/*)
			# what sysfs would show is made and then not used
			echo -I"$OUT/core/drivers/gpu/drm/i915" -include r5_i915_config.h \
				-Wno-pointer-sign -Wno-unused-but-set-variable \
				-Wno-maybe-uninitialized -Wno-unused-variable \
				-Wno-unused-const-variable -Wno-address-of-packed-member \
				-fno-strict-overflow
			core_includes "${1#"$OUT/core/drivers/gpu/drm/i915/"}";;
		"$LINUX_SRC"/*)
			# warnings that Linux's own build leaves off
			echo -Wno-pointer-sign -Wno-unused-but-set-variable \
				-Wno-maybe-uninitialized;;
		*/r5_drm_no_screen.c)
			echo -iquote "$LINUX_SRC/drivers/gpu/drm";;
		*/r5_i915_no_screen.c|*/screen.c)
			echo -iquote "$I915" -I"$LAYER/i915" -I"$I915" -include \
				r5_i915_config.h -Wno-pointer-sign;;
	esac
}
