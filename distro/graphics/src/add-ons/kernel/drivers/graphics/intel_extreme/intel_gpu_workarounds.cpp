/*
 * SPDX-License-Identifier: MIT
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 *
 * PAT, workarounds, whitelist, MOCS and L3 cache control of a graphics
 * version 9 GPU (Comet Lake), each written and then read back. The lists
 * are the ones Linux 6.18 builds for Comet Lake and that the X1 trace
 * shows it writing:
 *   gt/intel_gtt.c        bdw_setup_private_ppat(), gtt_write_workarounds()
 *   gt/intel_workarounds.c gen9_gt_workarounds_init(),
 *                          cfl_gt_workarounds_init(), rcs_engine_wa_init(),
 *                          cfl_whitelist_build(), gen9_ctx_workarounds_init()
 *   gt/intel_mocs.c       skl_mocs_table, l3cc entries, init_mocs_table()
 *   gt/intel_sseu.c       gen9_sseu_info_init(), intel_sseu_make_rpcs()
 * The context workarounds are emitted into the ring by
 * intel_gpu_execlists.cpp; this file only holds their list.
 */


#include "intel_gpu.h"
#include "intel_gpu_regs.h"


struct gpu_workaround {
	uint32		reg;
	uint32		clear;		// bits cleared before set (RMW); 0 for masked
	uint32		set;		// for masked registers: the full masked value
	bool		masked;
	const char*	name;
};


static const gpu_workaround kGtWorkarounds[] = {
	// gen9_gt_workarounds_init()
	{ INTEL_GAM_ECOCHK, 0, INTEL_BDW_DISABLE_HDC_INVALIDATION, false,
		"GAM_ECOCHK" },
	// cfl_gt_workarounds_init()
	{ INTEL_GEN9_GAMT_ECO_REG_RW_IA, 0,
		INTEL_GAMT_ECO_ENABLE_IN_PLACE_DECOMPRESS, false,
		"GAMT_ECO_REG_RW_IA" },
	{ INTEL_MMCD_MISC_CTRL, 0, INTEL_MMCD_PCLA | INTEL_MMCD_HOTSPOT_EN, false,
		"MMCD_MISC_CTRL" },
	{ INTEL_GEN7_UCGCTL4, 0, INTEL_GEN8_EU_GAUNIT_CLOCK_GATE_DISABLE, false,
		"UCGCTL4" },
	// Intel A (13 Dec 2026): WAC6entrylatency:cfl, from
	// cfl_init_clock_gating() (intel_clock_gating.c), not the GT list; the
	// trace writes 0x400000ff before the GT reset. The display lines of
	// that function (CHICKEN_PAR1_1, GEN8_CHICKEN_DCPR_1, DISP_ARB_CTL)
	// belong to the display driver (#5263).
	{ INTEL_FBC_LLC_READ_CTRL, 0, INTEL_FBC_LLC_FULLY_OPEN, false,
		"FBC_LLC_READ_CTRL" },
};

static const gpu_workaround kRcsWorkarounds[] = {
	// rcs_engine_wa_init(), graphics version 9
	{ INTEL_GEN9_CSFE_CHICKEN1_RCS, 0,
		INTEL_MASKED_ENABLE(INTEL_GEN9_PREEMPT_GPGPU_SYNC_SWITCH_DISABLE),
		true, "CSFE_CHICKEN1_RCS" },
	{ INTEL_GEN7_FF_SLICE_CS_CHICKEN1, 0,
		INTEL_MASKED_ENABLE(INTEL_GEN9_FFSC_PERCTX_PREEMPT_CTRL), true,
		"FF_SLICE_CS_CHICKEN1" },
	{ INTEL_GEN8_GARBCNTL, 0, INTEL_GEN9_GAPS_TSV_CREDIT_DISABLE, false,
		"GARBCNTL" },
	{ INTEL_GEN9_SCRATCH_LNCF1, INTEL_GEN9_LNCF_NONIA_COHERENT_ATOMICS_ENABLE,
		0, false, "SCRATCH_LNCF1" },
	{ INTEL_GEN8_L3SQCREG4, INTEL_GEN8_LQSQ_NONIA_COHERENT_ATOMICS_ENABLE,
		INTEL_GEN8_LQSC_FLUSH_COHERENT_LINES, false,
		"L3SQCREG4" },
	{ INTEL_GEN9_SCRATCH1, INTEL_EVICTION_PERF_FIX_ENABLE,
		INTEL_GEN9_LBS_SLA_RETRY_TIMER_DECREMENT_ENABLE, false,
		"SCRATCH1" },
};


static bool
apply(intel_gpu& gpu, const gpu_workaround& wa)
{
	uint32 value;
	if (wa.masked)
		value = wa.set;
	else {
		uint32 old = intel_gpu_read(gpu, wa.reg);
		value = (old & ~wa.clear) | wa.set;
	}
	intel_gpu_write(gpu, wa.reg, value);
	return true;
}


static bool
verify(intel_gpu& gpu, const gpu_workaround& wa, const char* list)
{
	// wa_verify(): (current ^ set) & read_mask must be 0
	uint32 current = intel_gpu_read(gpu, wa.reg);
	uint32 readMask;
	uint32 expected;
	if (wa.masked) {
		readMask = wa.set >> 16;
		expected = wa.set & 0xffff;
	} else {
		readMask = wa.clear | wa.set;
		expected = wa.set;
	}
	if (((current ^ expected) & readMask) != 0) {
		INTEL_GPU_LOG("%s: %s 0x%05" B_PRIx32 " reads 0x%08" B_PRIx32
			", wanted 0x%08" B_PRIx32 " in 0x%08" B_PRIx32 "\n", list, wa.name,
			wa.reg, current, expected, readMask);
		return false;
	}
	return true;
}


static void
fuse_info(intel_gpu& gpu, uint32& sliceMask, uint32& subsliceMask,
	uint32& euPerSubslice)
{
	// gen9_sseu_info_init(): one slice register, then per slice the
	// subslice disable bits and the EU disable bytes
	uint32 fuse2 = intel_gpu_read(gpu, INTEL_GEN8_FUSE2);
	sliceMask = (fuse2 & INTEL_GEN8_F2_S_ENA_MASK) >> INTEL_GEN8_F2_S_ENA_SHIFT;
	uint32 subsliceDisable = (fuse2 & INTEL_GEN9_F2_SS_DIS_MASK)
		>> INTEL_GEN9_F2_SS_DIS_SHIFT;
	subsliceMask = ~subsliceDisable & ((1u << INTEL_GEN9_MAX_SUBSLICES) - 1);

	euPerSubslice = 0;
	for (uint32 slice = 0; slice < INTEL_GEN9_MAX_SLICES; slice++) {
		if ((sliceMask & (1u << slice)) == 0)
			continue;
		uint32 euDisable = intel_gpu_read(gpu, INTEL_GEN9_EU_DISABLE(slice));
		for (uint32 ss = 0; ss < INTEL_GEN9_MAX_SUBSLICES; ss++) {
			if ((subsliceMask & (1u << ss)) == 0)
				continue;
			uint32 disabled = (euDisable >> (ss * 8)) & 0xff;
			uint32 enabled = INTEL_GEN9_MAX_EUS_PER_SUBSLICE
				- __builtin_popcount(disabled);
			if (enabled > euPerSubslice)
				euPerSubslice = enabled;
		}
	}
}


void
intel_gpu_write_pat(intel_gpu& gpu)
{
	// bdw_setup_private_ppat(), PPAT entries 0..7:
	//   0 WB LLC, 1 WC LLC/eLLC, 2 WB eLLC override, 3 UC,
	//   4..7 WB LLC/eLLC with age 0..3
	intel_gpu_write(gpu, INTEL_GEN8_PRIVATE_PAT_LO, 0x00030907);
	intel_gpu_write(gpu, INTEL_GEN8_PRIVATE_PAT_HI, 0x3b2b1b0b);
}


status_t
intel_gpu_gt_workarounds(intel_gpu& gpu)
{
	int total = 0;
	int good = 0;

	// MCR steering (wa_init_mcr() for graphics version 9): point reads of
	// multicast registers at the first enabled slice and subslice.
	uint32 sliceMask, subsliceMask, euPerSubslice;
	fuse_info(gpu, sliceMask, subsliceMask, euPerSubslice);
	uint32 slice = sliceMask != 0 ? __builtin_ctz(sliceMask) : 0;
	uint32 subslice = subsliceMask != 0 ? __builtin_ctz(subsliceMask) : 0;
	uint32 mcr = intel_gpu_read(gpu, INTEL_GEN8_MCR_SELECTOR);
	uint32 steered = (mcr & ~(INTEL_GEN8_MCR_SLICE(3)
			| INTEL_GEN8_MCR_SUBSLICE(3)))
		| INTEL_GEN8_MCR_SLICE(slice) | INTEL_GEN8_MCR_SUBSLICE(subslice);
	if (steered != mcr)
		intel_gpu_write(gpu, INTEL_GEN8_MCR_SELECTOR, steered);
	INTEL_GPU_LOG("fuses: slices 0x%" B_PRIx32 ", subslices 0x%" B_PRIx32
		", %" B_PRIu32 " EUs per subslice, MCR 0x%08" B_PRIx32 "\n", sliceMask,
		subsliceMask, euPerSubslice, steered);

	for (size_t i = 0; i < B_COUNT_OF(kGtWorkarounds); i++)
		apply(gpu, kGtWorkarounds[i]);
	for (size_t i = 0; i < B_COUNT_OF(kGtWorkarounds); i++) {
		total++;
		if (verify(gpu, kGtWorkarounds[i], "GT"))
			good++;
	}

	// gtt_write_workarounds(), graphics version 9 path, and the GTT cache
	// enable the trace writes and reads back
	intel_gpu_write(gpu, INTEL_GEN8_L3_LRA_1_GPGPU,
		INTEL_GEN9_L3_LRA_1_GPGPU_DEFAULT_VALUE_SKL);
	uint32 gamw = intel_gpu_read(gpu, INTEL_GEN8_GAMW_ECO_DEV_RW_IA);
	intel_gpu_write(gpu, INTEL_GEN8_GAMW_ECO_DEV_RW_IA,
		gamw | INTEL_GAMW_ECO_ENABLE_64K_IPS_FIELD);
	intel_gpu_write(gpu, INTEL_HSW_GTT_CACHE_EN, INTEL_GTT_CACHE_EN_ALL);

	struct { uint32 reg, mask, value; const char* name; } gtt[] = {
		{ INTEL_GEN8_L3_LRA_1_GPGPU, ~0u,
			INTEL_GEN9_L3_LRA_1_GPGPU_DEFAULT_VALUE_SKL, "L3_LRA_1_GPGPU" },
		{ INTEL_GEN8_GAMW_ECO_DEV_RW_IA, INTEL_GAMW_ECO_ENABLE_64K_IPS_FIELD,
			INTEL_GAMW_ECO_ENABLE_64K_IPS_FIELD, "GAMW_ECO_DEV_RW_IA" },
		{ INTEL_HSW_GTT_CACHE_EN, ~0u, INTEL_GTT_CACHE_EN_ALL,
			"GTT_CACHE_EN" },
	};
	for (size_t i = 0; i < B_COUNT_OF(gtt); i++) {
		total++;
		uint32 current = intel_gpu_read(gpu, gtt[i].reg);
		if ((current & gtt[i].mask) == gtt[i].value)
			good++;
		else {
			INTEL_GPU_LOG("GTT: %s reads 0x%08" B_PRIx32 ", wanted 0x%08"
				B_PRIx32 "\n", gtt[i].name, current, gtt[i].value);
		}
	}

	INTEL_GPU_LOG("GT workarounds: %d of %d read back\n", good, total);
	return good == total ? B_OK : B_ERROR;
}


static uint32
mocs_value(uint32 index)
{
	// skl_mocs_table with unused_entries_index I915_MOCS_PTE (1):
	//   0 uncached (LE_1_UC | LE_TC_2_LLC_ELLC)       0x09
	//   1 PTE, LRU 3                                   0x30
	//   2 cached (LE_3_WB | LE_TC_2_LLC_ELLC | LRUM 3) 0x3b
	//   63 (LE_3_WB | LE_TC_1_LLC | LRUM 3)            0x37
	//   every other entry as entry 1
	switch (index) {
		case 0:
			return 0x09;
		case 2:
			return 0x3b;
		case 63:
			return 0x37;
		default:
			return 0x30;
	}
}


static uint32
l3cc_value(uint32 pair)
{
	// GEN9_LNCFCMOCS(i) holds entries 2i (low half) and 2i+1 (high half):
	// L3_ESC(0) | L3_SCC(0) | L3_CACHEABILITY: entry 0 (L3_1_UC) and
	// entry 63 (L3_1_UC in skl_mocs_table) 0x10, every other entry
	// L3_3_WB 0x30. The trace has 0x00300010 first, 0x00100030 last.
	uint32 low = (pair == 0) ? 0x10 : 0x30;
	uint32 high = (pair == 31) ? 0x10 : 0x30;
	return (high << 16) | low;
}


static void
write_l3cc(intel_gpu& gpu)
{
	for (uint32 i = 0; i < 32; i++)
		intel_gpu_write(gpu, INTEL_GEN9_LNCFCMOCS(i), l3cc_value(i));
}


status_t
intel_gpu_mocs(intel_gpu& gpu)
{
	// init_global_mocs()/init_mocs_table() for each engine and
	// init_l3cc_table(); the render engine writes its L3CC table again in
	// intel_mocs_init_engine(), as the trace shows.
	static const struct { uint32 first; const char* name; } kTables[] = {
		{ INTEL_GEN9_GFX_MOCS(0), "rcs0" },
		{ INTEL_GEN9_MFX0_MOCS(0), "vcs0" },
		{ INTEL_GEN9_VEBOX_MOCS(0), "vecs0" },
		{ INTEL_GEN9_BLT_MOCS(0), "bcs0" },
	};

	write_l3cc(gpu);
	for (size_t t = 0; t < B_COUNT_OF(kTables); t++) {
		for (uint32 i = 0; i < INTEL_GEN9_NUM_MOCS_ENTRIES; i++)
			intel_gpu_write(gpu, kTables[t].first + i * 4, mocs_value(i));
	}
	write_l3cc(gpu);

	int total = 0;
	int good = 0;
	for (size_t t = 0; t < B_COUNT_OF(kTables); t++) {
		for (uint32 i = 0; i < INTEL_GEN9_NUM_MOCS_ENTRIES; i++) {
			total++;
			uint32 current = intel_gpu_read(gpu, kTables[t].first + i * 4);
			if (current == mocs_value(i))
				good++;
			else if (total - good <= 4) {
				INTEL_GPU_LOG("MOCS %s[%" B_PRIu32 "] reads 0x%08" B_PRIx32
					", wanted 0x%08" B_PRIx32 "\n", kTables[t].name, i, current,
					mocs_value(i));
			}
		}
	}
	for (uint32 i = 0; i < 32; i++) {
		total++;
		uint32 current = intel_gpu_read(gpu, INTEL_GEN9_LNCFCMOCS(i));
		if (current == l3cc_value(i))
			good++;
		else if (total - good <= 4) {
			INTEL_GPU_LOG("L3CC[%" B_PRIu32 "] reads 0x%08" B_PRIx32
				", wanted 0x%08" B_PRIx32 "\n", i, current, l3cc_value(i));
		}
	}

	INTEL_GPU_LOG("MOCS and L3CC: %d of %d read back\n", good, total);
	return good == total ? B_OK : B_ERROR;
}


status_t
intel_gpu_rcs_workarounds(intel_gpu& gpu)
{
	for (size_t i = 0; i < B_COUNT_OF(kRcsWorkarounds); i++)
		apply(gpu, kRcsWorkarounds[i]);

	// cfl_whitelist_build() -> gen9_whitelist_build(), in slot order
	const uint32 base = INTEL_RENDER_RING_BASE;
	const uint32 whitelist[] = {
		INTEL_GEN9_CTX_PREEMPT_REG,
		INTEL_GEN8_CS_CHICKEN1,
		INTEL_COMMON_SLICE_CHICKEN2,
		INTEL_GEN8_HDC_CHICKEN1,
		INTEL_PS_INVOCATION_COUNT | INTEL_NONPRIV_ACCESS_RD
			| INTEL_NONPRIV_RANGE_4,
	};
	uint32 slots[INTEL_NONPRIV_SLOTS];
	for (uint32 i = 0; i < INTEL_NONPRIV_SLOTS; i++) {
		// intel_engine_apply_whitelist(): unused slots point at RING_NOPID
		slots[i] = i < B_COUNT_OF(whitelist) ? whitelist[i]
			: INTEL_RING_NOPID(base);
		intel_gpu_write(gpu, INTEL_RING_FORCE_TO_NONPRIV(base, i), slots[i]);
	}

	int total = 0;
	int good = 0;
	for (size_t i = 0; i < B_COUNT_OF(kRcsWorkarounds); i++) {
		total++;
		if (verify(gpu, kRcsWorkarounds[i], "rcs0"))
			good++;
	}
	for (uint32 i = 0; i < INTEL_NONPRIV_SLOTS; i++) {
		total++;
		uint32 current = intel_gpu_read(gpu,
			INTEL_RING_FORCE_TO_NONPRIV(base, i));
		if (current == slots[i])
			good++;
		else {
			INTEL_GPU_LOG("whitelist slot %" B_PRIu32 " reads 0x%08" B_PRIx32
				", wanted 0x%08" B_PRIx32 "\n", i, current, slots[i]);
		}
	}

	INTEL_GPU_LOG("rcs0 workarounds and whitelist: %d of %d read back\n",
		good, total);
	return good == total ? B_OK : B_ERROR;
}


uint32
intel_gpu_rpcs(intel_gpu& gpu)
{
	// intel_sseu_make_rpcs() for graphics version 9 without slice or
	// subslice power gating: only the EU counts, enabled when the part has
	// EU power gating (more than two EUs per subslice). min = max = the
	// device's EUs per subslice.
	uint32 sliceMask, subsliceMask, euPerSubslice;
	fuse_info(gpu, sliceMask, subsliceMask, euPerSubslice);
	if (euPerSubslice <= 2)
		return 0;
	return INTEL_GEN8_RPCS_ENABLE
		| euPerSubslice << INTEL_GEN8_RPCS_EU_MAX_SHIFT
		| euPerSubslice << INTEL_GEN8_RPCS_EU_MIN_SHIFT;
}
