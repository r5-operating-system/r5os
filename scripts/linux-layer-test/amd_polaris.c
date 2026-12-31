/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A card of the kind before Vega: graphics 8, screens DCE 11.2. Its registers have
 * fixed places, there is no table of its parts and no security processor.
 */


#include <stdint.h>

#include <asic_reg/bif/bif_5_0_d.h>
#include <asic_reg/dce/dce_11_2_d.h>
#include <asic_reg/gca/gfx_8_0_d.h>
#include <asic_reg/gmc/gmc_8_1_d.h>
#include <asic_reg/oss/oss_3_0_d.h>
#include <asic_reg/smu/smu_7_1_3_d.h>

#include "amd_kind.h"


struct amd_kind kAmdPolaris = {
	.name = "GCN 4",
	.id = 0x67df,
	.revision = 0xe7,
	.leaves = 21,
	OLD_KIND,
	.draw_doorbell = mmCP_RB_DOORBELL_CONTROL,
	.safe_mode = mmRLC_SAFE_MODE,
	.far_window = mmSMC_IND_INDEX_11,
	.power_runs = ixFIRMWARE_FLAGS,
	.copiers = {
		{ mmSDMA0_GFX_RB_CNTL, mmSDMA0_GFX_RB_BASE, mmSDMA0_GFX_RB_RPTR_ADDR_HI,
			mmSDMA0_GFX_RB_RPTR_ADDR_LO, mmSDMA0_GFX_DOORBELL },
		{ mmSDMA1_GFX_RB_CNTL, mmSDMA1_GFX_RB_BASE, mmSDMA1_GFX_RB_RPTR_ADDR_HI,
			mmSDMA1_GFX_RB_RPTR_ADDR_LO, mmSDMA1_GFX_DOORBELL }
	},
	.wires = { mmDC_GPIO_DDC1_MASK, mmDC_GPIO_DDC2_MASK },
	.pins = mmDC_GPIO_HPD_A
};
