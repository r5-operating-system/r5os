# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Which files of Linux scripts/test-linux-layer.sh and
# scripts/check-linux-layer-haiku.sh build with the layer, and how. They read
# this file with "source", with ROOT, LAYER, OUT and LINUX_SRC set.

# list_of <i915, i915_screen (with its screen code) or amdgpu>
list_of()
{
	case "$1" in
		i915_screen) echo "$ROOT/docs/design/gpu-linux-core/i915-7.3.11-screen.tsv";;
		*) echo "$ROOT/docs/design/gpu-linux-core/$1-7.3.11.tsv";;
	esac
}

# taken <driver> <part>: those files of its list
taken()
{
	tr -d '\r' < "$(list_of "$1")" | awk -F'\t' -v part="$2" -v root="$LINUX_SRC/" \
		'$1 == "take" && $2 == part { print root $5 }'
}

mapfile -t LINUX_FILES < <(taken i915 shared)
# where the names of headers are looked up; those of AMD's own code come with the core
mapfile -t LINUX_HEADERS < <(for driver in ${CORES:-i915}; do
	taken "$driver" header
done | grep -v /drivers/gpu/drm/amd/ | sort -u)

I915="$LINUX_SRC/drivers/gpu/drm/i915"

# amd_clocks <folder> <compiler and flags>: the calculation of AMD's screen code
# that scripts/linux-layer-test/amd_clocks.c starts, in objects there. It knows
# nothing of the layer: AMD's files with the headers of distro/display/amd.
amd_clocks()
{
	local out="$1" file folder job jobs=()
	local dc="$LINUX_SRC/drivers/gpu/drm/amd/display/dc"
	local compat="$ROOT/distro/display/amd"
	shift
	mkdir -p "$out"
	# AMD's tables for Renoir, and the licence of the file they are in
	{
		sed -n '1,/\*\//p' "$dc/dml/dcn20/dcn20_fpu.c"
		sed -n '/^struct .* dcn2_1_\(ip\|soc\) = {/,/^};/{s/^struct/static const &/;p}' \
			"$dc/dml/dcn20/dcn20_fpu.c"
	} > "$out/amd_tables.h"
	local flags=(-std=gnu11 -MMD -w -fno-strict-aliasing -DLITTLEENDIAN_CPU=1
		-DATOM_BIG_ENDIAN=0 -DCONFIG_DRM_AMD_DC_FP=1 -I"$out")
	for folder in "$compat/compat/include" "$compat/dm" "$dc/.." "$dc" \
			"$dc/../include" "$dc/inc" "$dc/dml" "$dc/../dmub/inc" \
			"$dc/../modules/inc" "$dc/../../include" \
			"$dc/../../include/asic_reg" "$LINUX_SRC/include" \
			"$LINUX_SRC/include/drm"; do
		flags+=(-I"$folder")
	done
	for file in "$dc/dml/display_mode_vba.c" "$dc/dml/dcn21/display_mode_vba_21.c" \
			"$dc/dml/calcs/dcn_calc_math.c" \
			"$ROOT/scripts/linux-layer-test/amd_clocks.c"; do
		"$@" "${flags[@]}" -c "$file" -o "$out/$(basename "$file" .c).o" &
		jobs+=($!)
	done
	for job in "${jobs[@]}"; do
		wait "$job" || return 1
	done
}

# core_tree <driver>: only the listed files of it, in their own folders under
# OUT/core, with R5's files in the place of the GPL ones. "#include" with a file's
# own folder first can then not find Linux's. CORE_FILES is what to build.
core_tree()
{
	# not what another driver, or the same one without screens, left there
	rm -rf "$OUT/core"
	I915_FLAGS=()
	python3 "$ROOT/scripts/linux-core.py" tree "$LINUX_SRC" "$(list_of "$1")" \
		"$OUT/core" > /dev/null
	"core_tree_$1"
	mapfile -t CORE_FILES < <({ taken "$1" core; more_shared "$1"; } \
		| sed "s#^$LINUX_SRC/#$OUT/core/#")
	cp "$LAYER"/core/* "$OUT/core/drivers/gpu/drm/"
	CORE_FILES+=("$OUT"/core/drivers/gpu/drm/r5_drm_*.c)
	# R5's files have some of Linux's in them (#include), with R5's own part
	if [ "${1%_screen}" != i915 ]; then
		mapfile -t CORE_FILES < <(printf '%s\n' "${CORE_FILES[@]}" | grep -v \
			-e /scheduler/sched_main.c)
		CORE_FILES+=("$OUT/core/drivers/gpu/drm/r5_sched_main.c")
	fi
	if [ "$1" = amdgpu ]; then
		mapfile -t CORE_FILES < <(printf '%s\n' "${CORE_FILES[@]}" | grep -v \
			-e /amdgpu/amdgpu_cs.c -e /amdgpu/amdgpu_kms.c)
		CORE_FILES+=("$OUT"/core/drivers/gpu/drm/amd/amdgpu/r5_amdgpu*.c)
	fi
	if [ "${1%_screen}" = i915 ]; then
		local mine=(-e /i915/gem/i915_gem_execbuffer.c)
		[ "$1" != i915 ] || mine+=(-e /i915/i915_irq.c)
		mapfile -t CORE_FILES < <(printf '%s\n' "${CORE_FILES[@]}" | grep -v \
			"${mine[@]}")
		CORE_FILES+=("$OUT"/core/drivers/gpu/drm/i915/r5_i915*.c)
	fi
	if [ "$1" = xe ]; then
		mapfile -t CORE_FILES < <(printf '%s\n' "${CORE_FILES[@]}" | grep -v \
			-e /xe/xe_exec_queue.c -e /xe/xe_sync.c -e /xe/xe_device.c \
			-e /xe/xe_gpu_scheduler.c -e /xe/xe_exec.c -e /xe/xe_vm.c \
			-e '/xe/xe_gt[.]c' -e /xe/xe_lrc.c -e /xe/xe_wa.c \
			-e /xe/xe_guc_tlb_inval.c -e /xe/xe_guc_rc.c -e /xe/xe_gt_idle.c \
			-e /xe/xe_guc_ads.c -e /xe/xe_guc_submit.c)
		CORE_FILES+=("$OUT"/core/drivers/gpu/drm/xe/r5_xe*.c)
	fi
	# the lists of registers of AMD's cards include nothing
	mapfile -t CORE_HEADERS < <(find "$OUT/core/drivers" -name '*.h' \
		-not -path '*/asic_reg/*')
	mapfile -t CORE_INCLUDES < <(python3 "$ROOT/scripts/linux-core.py" includes \
		"${1%_screen}" | sed "s#^#-I$OUT/core/#")
}

# more_shared <driver>: shared files that i915 does not need, so that they are not
# in the layer: the scheduler of jobs and two helpers of DRM, for amdgpu
more_shared()
{
	taken "$1" shared | grep -vxF -f <(printf '%s\n' "${LINUX_FILES[@]}") || true
}

core_tree_amdgpu()
{
	local amdgpu="$OUT/core/drivers/gpu/drm/amd/amdgpu"
	[ ! -e "$amdgpu/amdgpu_vkms.h" ] || { echo "listed: amdgpu_vkms.h" >&2; return 1; }
	cp "$LAYER"/amdgpu/r5_amdgpu* "$LAYER/amdgpu/amdgpu_vkms.h" "$amdgpu/"
	cp "$LAYER"/screen/* "$OUT/core/drivers/gpu/drm/"
	local name display="$OUT/core/drivers/gpu/drm/amd/display"
	# these two of Linux have no licence text
	for name in modules/inc/mod_power.h dc/dce/dmub_abm_cacp.h; do
		[ ! -e "$display/$name" ] || { echo "listed: $name" >&2; return 1; }
		cp "$LAYER/amdgpu/$(basename "$name")" "$display/$name"
	done
	# nor has this one; AMD's own tool umr has the same list, under MIT
	name="$OUT/core/drivers/gpu/drm/amd/include/asic_reg/dcn/dcn_4_1_0_sh_mask.h"
	[ ! -e "$name" ] || { echo "listed: dcn_4_1_0_sh_mask.h" >&2; return 1; }
	python3 "$ROOT/scripts/linux-core.py" registers \
		"$ROOT/distro/third_party/umr/dcn_4_1_0.reg" "$name"
}

core_tree_i915()
{
	local name i915="$OUT/core/drivers/gpu/drm/i915"
	mkdir -p "$OUT/core/drivers/platform/x86"
	for name in i915_trace.h intel_uncore_trace.h \
			../../../platform/x86/intel_ips.h; do
		[ ! -e "$i915/$name" ] || { echo "listed: $name" >&2; return 1; }
		cp "$LAYER/i915/$(basename "$name")" "$i915/$name"
	done
	cp "$LAYER"/i915/r5_i915* "$i915/"
}

# what the compiler has to know for the i915 that is built
I915_FLAGS=()

core_tree_i915_screen()
{
	local i915="$OUT/core/drivers/gpu/drm/i915"
	core_tree_i915
	# the whole card is i915's: Linux's own way to the interrupt and the window
	rm "$i915"/r5_i915_irq.c "$i915"/r5_i915_place.c
	[ ! -e "$i915/display/intel_display_trace.h" ] \
		|| { echo "listed: intel_display_trace.h" >&2; return 1; }
	cp "$LAYER"/i915_screen/* "$i915/"
	mv "$i915/intel_display_trace.h" "$i915/display/"
	I915_FLAGS=(-DR5_I915_SCREEN)
	# what r5-screen-test needs, never in the driver of an image
	[ -n "${R5_OBJECT:-}" ] || I915_FLAGS+=(-DR5_SCREEN_TEST)
	cp "$LAYER"/screen/* "$OUT/core/drivers/gpu/drm/"
}

core_tree_xe()
{
	local name xe="$OUT/core/drivers/gpu/drm/xe" generated="$OUT/core/xe_generated"
	for name in "$LAYER"/xe/xe_*.h; do
		[ ! -e "$xe/$(basename "$name")" ] || { echo "listed: $name" >&2; return 1; }
	done
	cp "$LAYER"/xe/*.[ch] "$xe/"
	mkdir -p "$xe/tests"
	mv "$xe/xe_test.h" "$xe/tests/"
	# R5's lists of faults in the chips, made into C by the tool of xe itself
	mkdir -p "$generated/generated"
	gcc -w -o "$generated/tool" "$LINUX_SRC/drivers/gpu/drm/xe/xe_gen_wa_oob.c"
	for name in xe_wa_oob xe_device_wa_oob; do
		tr -d '\r' < "$LAYER/xe/$name.rules" > "$generated/$name.rules"
		"$generated/tool" "$generated/$name.rules" "$generated/generated/$name.c" \
			"$generated/generated/$name.h" || return 1
		# the licence of the list that they were made from
		sed -i '1i /* SPDX-License-Identifier: MIT */' \
			"$generated/generated/$name".[ch]
	done
}

# i915_includes <file of i915>: the headers that it uses and does not ask for,
# because it counts on another header for them. Found by the compiler with R5's
# i915_trace.h: the file uses a name, and this is the listed header that has it.
i915_includes()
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
	# r5_core.h and what R5's connections share, for R5's own files
	local SHARED_CORE=(-I"$OUT/core/drivers/gpu/drm"
		-I"$ROOT/distro/graphics/gpu-shell"
		-I"$ROOT/distro/graphics/headers/private/r5gpu")
	case "$1" in
		"$OUT"/core/*)
			# what sysfs would show is made and then not used
			echo "${CORE_INCLUDES[@]}" \
				-Wno-pointer-sign -Wno-unused-but-set-variable \
				-Wno-maybe-uninitialized -Wno-unused-variable \
				-Wno-unused-const-variable -Wno-address-of-packed-member \
				-Wno-unused-value -fno-strict-overflow
			case "$1" in
				*/drm/i915/*)
					echo -include r5_i915_config.h "${SHARED_CORE[@]}" \
						"${I915_FLAGS[@]}"
					# a look at the panel comes first (r5_i915_left_out.c)
					case "$1" in */i915_driver.c)
						[ ${#I915_FLAGS[@]} = 0 ] \
							|| echo -Dintel_irq_install=r5_i915_irq_install;;
					esac
					i915_includes "${1#"$OUT/core/drivers/gpu/drm/i915/"}";;
				*/drm/xe/*)
					echo -I"$OUT/core/xe_generated" -include r5_xe_config.h \
						"${SHARED_CORE[@]}";;
				*/drm/drm_gpuvm.c)
					# only xe has it
					echo -include r5_xe_config.h;;
				*/amdgpu/r5_amdgpu*.c)
					echo -include r5_amdgpu_config.h -Wno-array-bounds \
						"${SHARED_CORE[@]}";;
				*/drm/r5_drm_core.c|*/drm/r5_sched_main.c|*/drm/r5_drm_screen.c|*/drm/r5_drm_light.c)
					echo "${SHARED_CORE[@]}" "${I915_FLAGS[@]}";;
				*/drm/drm_panel.c)
					echo -DCONFIG_DRM_PANEL;;
				*/display/dc/dml*)
					# the calculations of AMD take more of the stack, as in
					# Linux's build; KERNEL-FLOAT.md has what was measured
					echo -include r5_amdgpu_config.h -Wno-array-bounds \
						-Wframe-larger-than=3072;;
				*/display/dc/dce/dce_aux.c)
					# an answer that nobody asked for goes to a variable of
					# the function, and the caller does not look at it
					echo -include r5_amdgpu_config.h -Wno-dangling-pointer;;
				*/amdgpu/amdgpu_bios.c)
					# only here: it reads the BIOS of a card from an ACPI table
					echo -include r5_amdgpu_config.h -DCONFIG_ACPI;;
				*/amdgpu/amdgpu_device.c)
					# each step is said before it happens, here and below
					echo -include r5_amdgpu_config.h -include r5_amdgpu_device.h \
						-include r5_amdgpu_steps.h -DR5_AMDGPU_POWER \
						-Wno-array-bounds;;
				*/swsmu/amdgpu_smu.c|*/amd/pm/amdgpu_dpm.c)
					echo -DR5_AMDGPU_POWER -include r5_amdgpu_config.h \
						-Wno-array-bounds;;
				*/amdgpu/amdgpu_psp.c|*/swsmu/smu_cmn.c \
					|*/amdgpu/gfx_v*_0.c|*/amdgpu/sdma_v*.c)
					echo -include r5_amdgpu_config.h -include r5_amdgpu_steps.h \
						-Wno-array-bounds;;
				*/amdgpu_dm/amdgpu_dm.c|*/amdgpu_dm/amdgpu_dm_dmub.c)
					echo -include r5_amdgpu_config.h \
						-include r5_amdgpu_dm_steps.h -Wno-array-bounds;;
				*/display/dc/dc_dmub_srv.c)
					echo -include r5_amdgpu_config.h \
						-include r5_amdgpu_dmub_steps.h -Wno-array-bounds;;
				*/drm/amd/*)
					# a table in the card is longer than its struct says
					echo -include r5_amdgpu_config.h -Wno-array-bounds;;
			esac;;
		"$LINUX_SRC"/*)
			# warnings that Linux's own build leaves off
			echo -Wno-pointer-sign -Wno-unused-but-set-variable \
				-Wno-maybe-uninitialized;;
		*/r5_drm_no_screen.c|*/r5_drm_entry.c)
			echo -iquote "$LINUX_SRC/drivers/gpu/drm";;
		*/r5_i915_no_screen.c|*/screen.c)
			echo -iquote "$I915" -I"$LAYER/i915" -I"$I915" -include \
				r5_i915_config.h -Wno-pointer-sign;;
	esac
}
