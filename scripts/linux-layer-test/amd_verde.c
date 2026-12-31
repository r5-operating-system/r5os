/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The oldest kind that amdgpu knows: graphics 6, screens DCE 6. No ring has a
 * doorbell, the two rings that calculate are like the one that draws, the copy
 * engines have packets of their own, and the registers are in another window.
 */


#include <stdint.h>

#include <asic_reg/bif/bif_3_0_d.h>
#include <asic_reg/dce/dce_6_0_d.h>
#include <asic_reg/gca/gfx_6_0_d.h>
#include <asic_reg/gmc/gmc_6_0_d.h>
#include <asic_reg/oss/oss_1_0_d.h>
#include <asic_reg/smu/smu_6_0_d.h>

#include "amd_kind.h"


/* what came with GCN 2 */
#define mmCP_HQD_ACTIVE		(NOWHERE + 0x20 + 7)
#define mmCPC_INT_STATUS	0
#define mmCP_RB0_BASE_HI	(NOWHERE + 6)

/* DMA1_REGISTER_OFFSET of sid.h */
#define SECOND(name)		((name) + 0x200)


struct amd_kind kAmdVerde = {
	.name = "GCN 1",
	.id = 0x683f,
	.revision = 0,
	.leaves = 21,
	OLD_KIND,
	.calls_inside = true,
	.first_copies = true,
	.registers_in_2 = true,
	.copy_source_2 = 244,
	.draw_write = mmCP_RB0_WPTR,
	.more_draws = {
		{ mmCP_RB1_CNTL, mmCP_RB1_BASE, mmCP_RB1_WPTR },
		{ mmCP_RB2_CNTL, mmCP_RB2_BASE, mmCP_RB2_WPTR }
	},
	.far_window = mmSMC_IND_INDEX_0,
	.copiers = {
		{ mmDMA_GFX_RB_CNTL, mmDMA_GFX_RB_BASE, mmDMA_GFX_RB_RPTR_ADDR_HI,
			mmDMA_GFX_RB_RPTR_ADDR_LO, 0, mmDMA_GFX_RB_WPTR },
		{ SECOND(mmDMA_GFX_RB_CNTL), SECOND(mmDMA_GFX_RB_BASE),
			SECOND(mmDMA_GFX_RB_RPTR_ADDR_HI), SECOND(mmDMA_GFX_RB_RPTR_ADDR_LO), 0,
			SECOND(mmDMA_GFX_RB_WPTR) }
	},
	/* the memory is ready as soon as its firmware is there */
	.always = { { mmMC_SEQ_TRAIN_WAKEUP_CNTL, 3u << 30 } },
	.wires = { mmDC_GPIO_DDC1_MASK, mmDC_GPIO_DDC2_MASK },
	.pins = mmDC_GPIO_HPD_A
};
