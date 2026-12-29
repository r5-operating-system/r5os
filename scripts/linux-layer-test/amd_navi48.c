/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * RDNA 4 (graphics 12.0 with MES, screens DCN 4.1).
 */


#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <asic_reg/gc/gc_12_0_0_offset.h>
#include <asic_reg/mmhub/mmhub_4_1_0_offset.h>
#include <asic_reg/oss/osssys_7_0_0_offset.h>
#include <asic_reg/dcn/dcn_4_1_0_offset.h>
#include <mes_v12_api_def.h>

#include "amd_kind.h"

#include "amd_mes.h"


static const struct amd_part kParts[] = {
	{ PART_GC, 0, { 12, 0, 1 }, { 0x1260, 0xa000, 0x1c000, 0x2402c00 } },
	{ PART_MMHUB, 0, { 4, 1, 0 }, { 0x1a000, 0x2408800 } },
	{ PART_ATHUB, 0, { 4, 1, 0 }, { 0xc00, 0x2408c00 } },
	{ PART_OSSSYS, 0, { 7, 0, 0 }, { 0x10a0, 0x240a000 } },
	{ PART_HDP, 0, { 7, 0, 0 }, { 0xf20, 0x240a400 } },
	{ PART_NBIF, 0, { 6, 3, 1 }, { 0, 0x14, 0xd20, 0x10400, 0x241b000 } },
	{ PART_MP0, 0, { 14, 0, 3 }, { 0x16000, 0x16200, 0xe00000, 0xe40000, 0x243fc00 } },
	{ PART_MP1, 0, { 14, 0, 3 }, { 0x16000, 0x16200, 0xe00000, 0xe40000, 0x243fc00 } },
	{ PART_SMUIO, 0, { 14, 0, 2 }, { 0x16800, 0x16a00, 0x440000, 0x2401000 } },
	{ PART_THM, 0, { 14, 0, 3 }, { 0x16600, 0x2400c00 } },
	{ PART_DMU, 0, { 4, 1, 0 }, { 0x12, 0xc0, 0x34c0, 0x9000, 0x2403c00 } },
	{ PART_DF, 0, { 4, 15, 0 }, { 0x7000, 0x240b800 } },
	{ PART_VCN, 0, { 5, 0, 0 }, { 0x7800, 0x7e00, 0x2403000 } },
	{ PART_UMC, 0, { 8, 14, 0 }, { 0x14000 } },
	{ PART_UMC, 1, { 8, 14, 0 }, { 0x14400 } },
	{ PART_UMC, 2, { 8, 14, 0 }, { 0x14800 } },
	{ PART_UMC, 3, { 8, 14, 0 }, { 0x14c00 } },
	{ PART_UMC, 4, { 8, 14, 0 }, { 0x15000 } },
	{ PART_UMC, 5, { 8, 14, 0 }, { 0x15400 } },
	{ PART_UMC, 6, { 8, 14, 0 }, { 0x15800 } },
	{ PART_UMC, 7, { 8, 14, 0 }, { 0x15c00 } },
	{ PART_SDMA0, 0, { 7, 0, 1 }, { 0x1260, 0xa000, 0x1c000, 0x2402c00 } },
	{ PART_SDMA0, 1, { 7, 0, 1 }, { 0x1260, 0xa000, 0x1c000, 0x2402c00 } },
	{ PART_LSDMA, 0, { 7, 0, 1 }, { 0x45000 } },
	{ 0 }
};


struct amd_kind kAmdNavi48 = {
	.name = "RDNA 4",
	.id = 0x7550,
	.revision = 0xc0,
	.own_memory = true,
	.leaves = 30,
	.memory_size = 4ull << 30,
	.window_size = 256ull << 20,
	.registers_size = 1 << 20,
	.parts = kParts,
	.engines = 4,
	.copy_clients = { 0x0a, 0x0a },
	.copy_source = 49,
	.security = 0x16040,
	.power = 0x16240,
	.power_file = "smu_14_0_3.bin",
	.power_place = 0x4ff00,
	.power_size = 0x16b4,
	.power_version = 0x2e,
	.mes = read_mes,
};


void
amd_navi48_registers(struct amd_kind* kind)
{
	/* nbif_6_3_1_offset.h: BIF_BX_PF0_RSMU_INDEX */
	kind->far_window = 0x14;
	COMMON_REGISTERS(kind, reg, GC, MM);
	SCREEN_REGISTERS(kind, reg);
	kind->copiers[0] = (struct amd_copier){
		AT(PART_GC, regSDMA0_QUEUE0_RB_CNTL),
		AT(PART_GC, regSDMA0_QUEUE0_RB_BASE),
		AT(PART_GC, regSDMA0_QUEUE0_RB_RPTR_ADDR_HI),
		AT(PART_GC, regSDMA0_QUEUE0_RB_RPTR_ADDR_LO),
		AT(PART_GC, regSDMA0_QUEUE0_DOORBELL_OFFSET) };
	kind->copiers[1] = (struct amd_copier){
		AT(PART_GC, regSDMA1_QUEUE0_RB_CNTL),
		AT(PART_GC, regSDMA1_QUEUE0_RB_BASE),
		AT(PART_GC, regSDMA1_QUEUE0_RB_RPTR_ADDR_HI),
		AT(PART_GC, regSDMA1_QUEUE0_RB_RPTR_ADDR_LO),
		AT(PART_GC, regSDMA1_QUEUE0_DOORBELL_OFFSET) };
	kind->power_gates[0] = AT(PART_DMU, regDOMAIN0_PG_CONFIG);
	kind->power_gates[1] = AT(PART_DMU, regDOMAIN1_PG_CONFIG);
	kind->power_gates[2] = AT(PART_DMU, regDOMAIN2_PG_CONFIG);
	kind->power_gates[3] = AT(PART_DMU, regDOMAIN3_PG_CONFIG);
	kind->power_gates[4] = AT(PART_DMU, regDOMAIN16_PG_CONFIG);
	kind->power_gates[5] = AT(PART_DMU, regDOMAIN17_PG_CONFIG);
	kind->power_gates[6] = AT(PART_DMU, regDOMAIN18_PG_CONFIG);
	kind->power_gates[7] = AT(PART_DMU, regDOMAIN19_PG_CONFIG);
	kind->power_gates[8] = AT(PART_DMU, regDOMAIN22_PG_CONFIG);
	kind->power_gates[9] = AT(PART_DMU, regDOMAIN23_PG_CONFIG);
	kind->power_gates[10] = AT(PART_DMU, regDOMAIN24_PG_CONFIG);
	kind->power_gates[11] = AT(PART_DMU, regDOMAIN25_PG_CONFIG);
	kind->always[0].place = AT(PART_GC, regRLC_RLCS_BOOTLOAD_STATUS);
	kind->always[0].value = 1u << 31;
	kind->always[1].place = AT(PART_GC, regCP_MES_GP3_LO);
	kind->always[1].value = 0x97;
}
