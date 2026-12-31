/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * An older card: graphics 7, screens DCE 8. It has no doorbells for its rings that
 * draw and copy, and its interrupts go through its own table.
 */


#include <stdint.h>

#include <asic_reg/bif/bif_4_1_d.h>
#include <asic_reg/dce/dce_8_0_d.h>
#include <asic_reg/gca/gfx_7_2_d.h>
#include <asic_reg/gmc/gmc_7_1_d.h>
#include <asic_reg/oss/oss_2_0_d.h>
#include <asic_reg/smu/smu_7_0_1_d.h>

#include "amd_kind.h"


struct amd_kind kAmdBonaire = {
	.name = "GCN 2",
	.id = 0x6649,
	.revision = 0,
	.leaves = 21,
	OLD_KIND,
	.calls_inside = true,
	.short_copies = true,
	.draw_write = mmCP_RB0_WPTR,
	.safe_mode = mmRLC_GPR_REG2,
	.far_window = mmSMC_IND_INDEX_0,
	.power_runs = ixFIRMWARE_FLAGS,
	.copiers = {
		{ mmSDMA0_GFX_RB_CNTL, mmSDMA0_GFX_RB_BASE, mmSDMA0_GFX_RB_RPTR_ADDR_HI,
			mmSDMA0_GFX_RB_RPTR_ADDR_LO, 0, mmSDMA0_GFX_RB_WPTR },
		{ mmSDMA1_GFX_RB_CNTL, mmSDMA1_GFX_RB_BASE, mmSDMA1_GFX_RB_RPTR_ADDR_HI,
			mmSDMA1_GFX_RB_RPTR_ADDR_LO, 0, mmSDMA1_GFX_RB_WPTR }
	},
	.wires = { mmDC_GPIO_DDC1_MASK, mmDC_GPIO_DDC2_MASK },
	.pins = mmDC_GPIO_HPD_A
};
