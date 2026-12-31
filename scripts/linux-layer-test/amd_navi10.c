/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * RDNA 1 (graphics 10.1, screens DCN 2.0 without a processor of their own). The
 * places are those of AMD's navi10_ip_offset.h.
 */


#include <stddef.h>
#include <stdint.h>

#include <asic_reg/gc/gc_10_1_0_offset.h>
#include <asic_reg/mmhub/mmhub_2_0_0_offset.h>
#include <asic_reg/oss/osssys_5_0_0_offset.h>
#include <asic_reg/dcn/dcn_2_0_0_offset.h>

#include "amd_kind.h"


static const struct amd_part kParts[] = {
	{ PART_GC, 0, { 10, 1, 10 }, { 0x1260, 0xa000 } },
	{ PART_MMHUB, 0, { 2, 0, 0 }, { 0x1a000 } },
	{ PART_ATHUB, 0, { 2, 0, 0 }, { 0xc00 } },
	{ PART_OSSSYS, 0, { 5, 0, 0 }, { 0x10a0 } },
	{ PART_HDP, 0, { 5, 0, 0 }, { 0xf20 } },
	{ PART_NBIF, 0, { 2, 3, 0 }, { 0, 0x14, 0xd20, 0x10400 } },
	{ PART_MP0, 0, { 11, 0, 0 }, { 0x16000 } },
	{ PART_MP1, 0, { 11, 0, 0 }, { 0x16000 } },
	{ PART_SMUIO, 0, { 11, 0, 0 }, { 0x16800, 0x16a00 } },
	{ PART_THM, 0, { 11, 0, 0 }, { 0x16600 } },
	{ PART_DMU, 0, { 2, 0, 0 }, { 0x12, 0xc0, 0x34c0, 0x9000 } },
	{ PART_DF, 0, { 3, 0, 0 }, { 0x7000 } },
	{ PART_VCN, 0, { 2, 0, 0 }, { 0x7800, 0x7e00 } },
	{ PART_SDMA0, 0, { 5, 0, 0 }, { 0x1260, 0xa000 } },
	{ PART_SDMA1, 0, { 5, 0, 0 }, { 0x1260, 0xa000 } },
	{ 0 }
};


struct amd_kind kAmdNavi10 = {
	.name = "RDNA 1",
	.id = 0x731f,
	.revision = 0xc1,
	.own_memory = true,
	.leaves = 49,
	.memory_size = 4ull << 30,
	.window_size = 256ull << 20,
	.registers_size = 512 << 10,
	.parts = kParts,
	.engines = 2,
	/* without video (VCN 2.0, JPEG) */
	.leave_out = 1 << 8 | 1 << 9,
	/* soc15_ih_clientid.h: SDMA0, SDMA1 */
	.copy_clients = { 8, 9 },
	.copy_source = 224,
	.security = 0x16040,
	.power = 0x16240,
	/* one of the three tables in navi10_smc.bin */
	.power_table = 0x88b,
	/* smu_v11_0_ppsmc.h asks for a clock with a number one higher than the others */
	.power_clocks = 1,
	/* a program in this BIOS, that of a processor, sets the divider for its 48 MHz */
	.screens_clock = 4800,
};


void
amd_navi10_registers(struct amd_kind* kind)
{
	COMMON_REGISTERS(kind, mm, GC, MM);
	kind->copiers[0] = (struct amd_copier){
		AT(PART_GC, mmSDMA0_GFX_RB_CNTL),
		AT(PART_GC, mmSDMA0_GFX_RB_BASE),
		AT(PART_GC, mmSDMA0_GFX_RB_RPTR_ADDR_HI),
		AT(PART_GC, mmSDMA0_GFX_RB_RPTR_ADDR_LO),
		AT(PART_GC, mmSDMA0_GFX_DOORBELL_OFFSET) };
	kind->copiers[1] = (struct amd_copier){
		AT(PART_GC, mmSDMA1_GFX_RB_CNTL),
		AT(PART_GC, mmSDMA1_GFX_RB_BASE),
		AT(PART_GC, mmSDMA1_GFX_RB_RPTR_ADDR_HI),
		AT(PART_GC, mmSDMA1_GFX_RB_RPTR_ADDR_LO),
		AT(PART_GC, mmSDMA1_GFX_DOORBELL_OFFSET) };
	kind->power_gates[0] = AT(PART_DMU, mmDOMAIN0_PG_CONFIG);
	kind->power_gates[1] = AT(PART_DMU, mmDOMAIN1_PG_CONFIG);
	kind->power_gates[2] = AT(PART_DMU, mmDOMAIN2_PG_CONFIG);
	kind->power_gates[3] = AT(PART_DMU, mmDOMAIN3_PG_CONFIG);
	kind->power_gates[4] = AT(PART_DMU, mmDOMAIN4_PG_CONFIG);
	kind->power_gates[5] = AT(PART_DMU, mmDOMAIN5_PG_CONFIG);
	kind->power_gates[6] = AT(PART_DMU, mmDOMAIN6_PG_CONFIG);
	kind->power_gates[7] = AT(PART_DMU, mmDOMAIN7_PG_CONFIG);
	kind->power_gates[8] = AT(PART_DMU, mmDOMAIN8_PG_CONFIG);
	kind->power_gates[9] = AT(PART_DMU, mmDOMAIN9_PG_CONFIG);
	kind->power_gates[10] = AT(PART_DMU, mmDOMAIN10_PG_CONFIG);
	kind->power_gates[11] = AT(PART_DMU, mmDOMAIN11_PG_CONFIG);
	kind->power_gates[12] = AT(PART_DMU, mmDOMAIN16_PG_CONFIG);
	kind->power_gates[13] = AT(PART_DMU, mmDOMAIN17_PG_CONFIG);
	kind->power_gates[14] = AT(PART_DMU, mmDOMAIN18_PG_CONFIG);
	kind->power_gates[15] = AT(PART_DMU, mmDOMAIN19_PG_CONFIG);
	kind->power_gates[16] = AT(PART_DMU, mmDOMAIN20_PG_CONFIG);
	kind->power_gates[17] = AT(PART_DMU, mmDOMAIN21_PG_CONFIG);
	kind->readers[0] = AT(PART_DMU, mmHUBP0_DCHUBP_CNTL);
	kind->readers[1] = AT(PART_DMU, mmHUBP1_DCHUBP_CNTL);
	kind->readers[2] = AT(PART_DMU, mmHUBP2_DCHUBP_CNTL);
	kind->readers[3] = AT(PART_DMU, mmHUBP3_DCHUBP_CNTL);
	kind->readers[4] = AT(PART_DMU, mmHUBP4_DCHUBP_CNTL);
	kind->readers[5] = AT(PART_DMU, mmHUBP5_DCHUBP_CNTL);
	kind->first[0].place = AT(PART_DMU, mmDCHUBBUB_GLOBAL_TIMER_CNTL);
	kind->first[0].value = 1 << 12 | 1;
	kind->first[1].place = AT(PART_GC, mmGB_ADDR_CONFIG);
	kind->first[1].value = 0x44;
	kind->always[0].place = AT(PART_GC, mmRLC_RLCS_BOOTLOAD_STATUS);
	kind->always[0].value = 1u << 31;
}
