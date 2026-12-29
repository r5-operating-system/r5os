/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A card of the kind before Vega: graphics 8, screens DCE 11.2. Its registers have
 * fixed places, there is no table of its parts and no security processor.
 */


#include <stdint.h>

#include <asic_reg/bif/bif_5_0_d.h>
#include <asic_reg/gca/gfx_8_0_d.h>
#include <asic_reg/gmc/gmc_8_1_d.h>
#include <asic_reg/oss/oss_3_0_d.h>
#include <asic_reg/smu/smu_7_1_3_d.h>

#include "amd_kind.h"


/* where nothing is: for what this kind does not have */
#define NOWHERE		0xff00


struct amd_kind kAmdPolaris = {
	.name = "GCN 4",
	.id = 0x67df,
	.revision = 0xe7,
	.own_memory = true,
	.leaves = 20,
	.old = true,
	.memory_size = 4ull << 30,
	.window_size = 256ull << 20,
	.registers_size = 512 << 10,
	/* without video (UVD, VCE) */
	.leave_out = 1 << 7 | 1 << 8,
	.no_clocks = true,
	.copy_source = 224,
	.security = 0x16040,
	.power = 0x16240,
	.select = mmSRBM_GFX_CNTL,
	.queue = mmCP_HQD_ACTIVE - 7,
	.queue_calls = mmCPC_INT_STATUS,
	.draw_control = mmCP_RB0_CNTL,
	.draw_base = mmCP_RB0_BASE,
	.draw_base_high = mmCP_RB0_BASE_HI,
	.draw_doorbell = mmCP_RB_DOORBELL_CONTROL,
	.safe_mode = mmRLC_SAFE_MODE,
	.far_window = mmSMC_IND_INDEX_11,
	.clock = mmRLC_GPU_CLOCK_COUNT_LSB,
	/* a flush is asked in one place, and nobody waits for it there */
	.graphics = { NOWHERE, NOWHERE + 5, mmVM_CONTEXT0_PAGE_TABLE_BASE_ADDR,
		mmVM_CONTEXT0_PAGE_TABLE_START_ADDR, mmVM_CONTEXT0_PAGE_TABLE_END_ADDR,
		NOWHERE + 0x10, NOWHERE + 0x10, NOWHERE + 0x10 },
	.memory = { NOWHERE, NOWHERE + 5, NOWHERE + 6, NOWHERE + 6, NOWHERE + 6,
		NOWHERE + 0x10, NOWHERE + 0x10, NOWHERE + 0x10 },
	.copiers = {
		{ mmSDMA0_GFX_RB_CNTL, mmSDMA0_GFX_RB_BASE, mmSDMA0_GFX_RB_RPTR_ADDR_HI,
			mmSDMA0_GFX_RB_RPTR_ADDR_LO, mmSDMA0_GFX_DOORBELL },
		{ mmSDMA1_GFX_RB_CNTL, mmSDMA1_GFX_RB_BASE, mmSDMA1_GFX_RB_RPTR_ADDR_HI,
			mmSDMA1_GFX_RB_RPTR_ADDR_LO, mmSDMA1_GFX_DOORBELL }
	},
	.ih_control = mmIH_RB_CNTL,
	.ih_base = mmIH_RB_BASE,
	.ih_base_high = NOWHERE + 6,
	.ih_write = mmIH_RB_WPTR,
	.ih_report_high = mmIH_RB_WPTR_ADDR_HI,
	.ih_report_low = mmIH_RB_WPTR_ADDR_LO,
	.first = {
		{ mmCONFIG_MEMSIZE, 4096 },
		{ mmBIOS_SCRATCH_7, 0x200 },
		{ mmMC_VM_FB_LOCATION, 0x80ff8000 },
		/* no window to the computer's memory without a table */
		{ NOWHERE + 3, 1 }
	}
};
