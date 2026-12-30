/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * RDNA 2 with memory of its own (graphics 10.3, screens DCN 3.0).
 */


#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <asic_reg/gc/gc_10_3_0_offset.h>
#include <asic_reg/mmhub/mmhub_2_0_0_offset.h>
#include <asic_reg/oss/osssys_5_0_0_offset.h>
#include <asic_reg/dcn/dcn_3_0_0_offset.h>

#include "amd_kind.h"


static const struct amd_part kParts[] = {
	{ PART_GC, 0, { 10, 3, 0 }, { 0x1260, 0xa000, 0x1c000, 0x2402c00 } },
	{ PART_MMHUB, 0, { 2, 1, 0 }, { 0x1a000, 0x2408800 } },
	{ PART_ATHUB, 0, { 2, 1, 0 }, { 0xc00, 0x2408c00 } },
	{ PART_OSSSYS, 0, { 5, 0, 3 }, { 0x10a0, 0x240a000 } },
	{ PART_HDP, 0, { 5, 0, 3 }, { 0xf20, 0x240a400 } },
	{ PART_NBIF, 0, { 3, 3, 0 }, { 0, 0x14, 0xd20, 0x10400, 0x241b000 } },
	{ PART_MP0, 0, { 11, 0, 7 }, { 0x16000, 0xdc0000, 0xe00000, 0xe40000, 0x243fc00 } },
	{ PART_MP1, 0, { 11, 0, 7 }, { 0x16000, 0xdc0000, 0xe00000, 0xe40000, 0x243fc00 } },
	{ PART_SMUIO, 0, { 11, 0, 6 }, { 0x16800, 0x16a00, 0x440000, 0x2401000 } },
	{ PART_THM, 0, { 11, 0, 7 }, { 0x16600, 0x2400c00 } },
	{ PART_DMU, 0, { 3, 0, 0 }, { 0x12, 0xc0, 0x34c0, 0x9000, 0x2403c00 } },
	{ PART_DF, 0, { 3, 0, 0 }, { 0x7000, 0x240b800 } },
	{ PART_VCN, 0, { 3, 0, 0 }, { 0x7800, 0x7e00, 0x2403000 } },
	{ PART_UMC, 0, { 8, 7, 0 }, { 0x14000 } },
	{ PART_UMC, 1, { 8, 7, 0 }, { 0x14400 } },
	{ PART_UMC, 2, { 8, 7, 0 }, { 0x14800 } },
	{ PART_UMC, 3, { 8, 7, 0 }, { 0x14c00 } },
	{ PART_UMC, 4, { 8, 7, 0 }, { 0x15000 } },
	{ PART_UMC, 5, { 8, 7, 0 }, { 0x15400 } },
	{ PART_UMC, 6, { 8, 7, 0 }, { 0x15800 } },
	{ PART_UMC, 7, { 8, 7, 0 }, { 0x15c00 } },
	{ PART_SDMA0, 0, { 5, 2, 0 }, { 0x1260, 0xa000, 0x1c000, 0x2402c00 } },
	{ PART_SDMA1, 0, { 5, 2, 0 }, { 0x1260, 0xa000, 0x1c000, 0x2402c00 } },
	{ PART_SDMA2, 0, { 5, 2, 0 }, { 0x1260, 0xa000, 0x1c000, 0x2402c00 } },
	{ PART_SDMA3, 0, { 5, 2, 0 }, { 0x1260, 0xa000, 0x1c000, 0x2402c00 } },
	{ 0 }
};


struct amd_kind kAmdNavi21 = {
	.name = "RDNA 2",
	.id = 0x73bf,
	.revision = 0xc1,
	.own_memory = true,
	.leaves = 49,
	.memory_size = 4ull << 30,
	.window_size = 256ull << 20,
	.registers_size = 1 << 20,
	.parts = kParts,
	.engines = 4,
	/* soc15_ih_clientid.h: SDMA0, SDMA1, ACP, ISP */
	.copy_clients = { 8, 9, 1, 5 },
	.copy_source = 224,
	.security = 0x16040,
	.power = 0x16240,
	.power_table = 0x98b,
	.power_version = 0x40,
};


void
amd_navi21_registers(struct amd_kind* kind)
{
	COMMON_REGISTERS(kind, mm, GC, MM);
	SCREEN_REGISTERS(kind, mm);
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
	kind->copiers[2] = (struct amd_copier){
		AT(PART_GC, mmSDMA2_GFX_RB_CNTL),
		AT(PART_GC, mmSDMA2_GFX_RB_BASE),
		AT(PART_GC, mmSDMA2_GFX_RB_RPTR_ADDR_HI),
		AT(PART_GC, mmSDMA2_GFX_RB_RPTR_ADDR_LO),
		AT(PART_GC, mmSDMA2_GFX_DOORBELL_OFFSET) };
	kind->copiers[3] = (struct amd_copier){
		AT(PART_GC, mmSDMA3_GFX_RB_CNTL),
		AT(PART_GC, mmSDMA3_GFX_RB_BASE),
		AT(PART_GC, mmSDMA3_GFX_RB_RPTR_ADDR_HI),
		AT(PART_GC, mmSDMA3_GFX_RB_RPTR_ADDR_LO),
		AT(PART_GC, mmSDMA3_GFX_DOORBELL_OFFSET) };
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
	kind->always[0].place = AT(PART_GC, mmRLC_RLCS_BOOTLOAD_STATUS);
	kind->always[0].value = 1u << 31;
}
