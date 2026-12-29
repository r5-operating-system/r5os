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

# linux_flags <file>: what else the compiler needs for it
linux_flags()
{
	case "$1" in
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
