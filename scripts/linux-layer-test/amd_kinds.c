/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The kinds with graphics 9. Their registers are at the same places.
 */


#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "amd_kind.h"


/* the places are those of AMD's renoir_ip_offset.h */
static const struct amd_part kParts[] = {
	{ PART_GC, 0, { 9, 3, 0 }, { 0x2000, 0xa000, 0x2402c00 } },
	{ PART_HDP, 0, { 4, 1, 2 }, { 0xf20, 0x240a400 } },
	{ PART_SDMA0, 0, { 4, 1, 2 }, { 0x1260, 0x240a800 } },
	{ PART_MMHUB, 0, { 9, 3, 0 }, { 0x1a000, 0x2408800 } },
	{ PART_ATHUB, 0, { 9, 3, 0 }, { 0xc20, 0x2408c00 } },
	{ PART_NBIF, 0, { 7, 0, 1 }, { 0, 0x14, 0xd20, 0x10400, 0x241b000 } },
	{ PART_MP0, 0, { 12, 0, 1 }, { 0x16000, 0x243fc00, 0xdc0000, 0xe00000, 0xe40000 } },
	{ PART_MP1, 0, { 12, 0, 1 }, { 0x16000, 0x2400400, 0xe80000, 0xec0000, 0xf00000 } },
	{ PART_VCN, 0, { 2, 2, 0 }, { 0x7800, 0x7e00, 0x2403000 } },
	{ PART_DF, 0, { 2, 1, 0 }, { 0x7000, 0x240b800 } },
	{ PART_DMU, 0, { 2, 1, 0 }, { 0x12, 0xc0, 0x34c0, 0x9000, 0x2403c00 } },
	{ PART_OSSSYS, 0, { 4, 2, 0 }, { 0x10a0, 0x240a000 } },
	{ PART_SMUIO, 0, { 12, 0, 1 }, { 0x16800, 0x16a00, 0x2401000, 0x440000 } },
	{ PART_THM, 0, { 12, 0, 1 }, { 0x16600, 0x2400c00 } },
	{ PART_CLK, 0, { 12, 0, 1 }, { 0x16c00, 0x16e00, 0x17000, 0x17e00 } },
	{ PART_UMC, 0, { 8, 1, 2 }, { 0x14000, 0x2425800 } },
	{ 0 }
};

/* gc_9_0_offset.h, mmhub_9_3_0_offset.h, osssys_4_0_offset.h, sdma0_4_1_offset.h */
#define GRAPHICS_9 \
	.memory_size = 512ull << 20, \
	.window_size = 256ull << 20, \
	.registers_size = 512 << 10, \
	.copy_clients = { 8 }, \
	.warnings = 1, \
	.copy_source = 224, \
	.security = 0x16040, \
	.power = 0x16240, \
	.select = 0x2022, \
	.queue = 0x3240, \
	.draw_control = 0x3041, \
	.draw_base = 0x3040, \
	.draw_base_high = 0x30b1, \
	.draw_doorbell = 0x3059, \
	.safe_mode = 0xec05, \
	.clock = 0x6c24, \
	.graphics = { 0x2980, 0x296b, 0x28eb, 0x290b, 0x292b, 0x28a3, 0x28b5, 0x2891 }, \
	.memory = { 0x1a82c, 0x1a817, 0x1a72b, 0x1a74b, 0x1a76b, 0x1a6e3, 0x1a6f5, 0x1a6d1 }, \
	.copiers = { { 0x12e0, 0x12e1, 0x12e8, 0x12e9, 0x130b } }, \
	.ih_control = 0x1120, \
	.ih_base = 0x1121, \
	.ih_base_high = 0x1122, \
	.ih_write = 0x1124, \
	.ih_report_high = 0x1125, \
	.ih_report_low = 0x1126

/* graphics 9.3, screens DCN 2.1: the kind of the first computer */
struct amd_kind kAmdRenoir = {
	.name = "Vega in a processor, 9.3",
	.id = 0x15e7,
	.revision = 0xc2,
	.power_version = 14,
	.leaves = 20,
	.parts = kParts,
	.video = true,
	GRAPHICS_9,
	/* dcn_2_1_0_offset.h */
	.screen_control = 0x6760,
	.screen_state = 0x674d,
	.screen_write = 0x6740,
	.screen_read = 0x6741,
	.screen_word = 0x6762,
	.screen_answer = 0x6754,
	.power_gates = { 0x3540, 0x3542, 0x3544, 0x3546, 0x3548, 0x354a, 0x354c, 0x354e,
		0x3561, 0x3563, 0x3565 },
	/* the clock of the screens is on */
	.first = { { 0x358a, 1 << 16 }, { 0x39df, 1 << 12 | 1 } }
};

/* graphics 9.1, screens DCN 1.0 without a processor of their own; there is no table
   of the parts, and the video engine is another one, which nobody plays here */
struct amd_kind kAmdRaven = {
	.name = "Vega in a processor, 9.1",
	.id = 0x15dd,
	.revision = 0xc4,
	.power_version = 6,
	.leaves = 21,
	.leave_out = 1 << 8,
	GRAPHICS_9,
	/* dcn_1_0_offset.h */
	.power_gates = { 0x354a, 0x354c, 0x354e, 0x3550, 0x3552, 0x3554, 0x3556, 0x3558 },
	.first = { { 0x39df, 1 << 12 | 1 } }
};

/* graphics 9.0, screens DCE 12, with memory of its own; amdgpu knows its parts, and
   the places are those of vega10_ip_offset.h */
struct amd_kind kAmdVega10 = {
	GRAPHICS_9,
	.name = "Vega 10",
	.id = 0x687f,
	.revision = 0xc1,
	.leaves = 52,
	.own_memory = true,
	.memory_size = 4ull << 30,
	/* without video (UVD, VCE) */
	.leave_out = 1 << 8 | 1 << 9,
	.no_clocks = true,
	/* soc15_ih_clientid.h: SDMA0, SDMA1 */
	.copy_clients = { 8, 9, 8, 9 },
	/* a ring for everybody and one for the tables of addresses, in each of the two */
	.copiers = { { 0x12e0, 0x12e1, 0x12e8, 0x12e9, 0x130b },
		{ 0x14e0, 0x14e1, 0x14e8, 0x14e9, 0x150b },
		{ 0x1340, 0x1341, 0x1348, 0x1349, 0x136b },
		{ 0x1540, 0x1541, 0x1548, 0x1549, 0x156b } },
	.copy_pages = 3,
	/* it reads nothing of clocks: no warning */
	.warnings = 0,
	/* dce_12_0_offset.h has the plugs that much lower than dcn_2_1_0_offset.h */
	.pins_lower = 0x7ea
};


struct amd_kind*
amd_kind_get(void)
{
	static const struct {
		const char* name;
		struct amd_kind* kind;
		void (*registers)(struct amd_kind* kind);
	} kKinds[] = {
		{ "renoir", &kAmdRenoir, NULL },
		{ "raven", &kAmdRaven, NULL },
		{ "verde", &kAmdVerde, NULL },
		{ "bonaire", &kAmdBonaire, NULL },
		{ "polaris", &kAmdPolaris, NULL },
		{ "vega10", &kAmdVega10, NULL },
		{ "navi10", &kAmdNavi10, amd_navi10_registers },
		{ "navi21", &kAmdNavi21, amd_navi21_registers },
		{ "navi31", &kAmdNavi31, amd_navi31_registers },
		{ "strix", &kAmdStrix, amd_strix_registers },
		{ "navi48", &kAmdNavi48, amd_navi48_registers },
	};
	const char* name = getenv("KIND");
	unsigned int i;

	if (name == NULL)
		return &kAmdRenoir;
	for (i = 0; i < sizeof(kKinds) / sizeof(kKinds[0]); i++) {
		if (strcmp(kKinds[i].name, name) == 0) {
			if (kKinds[i].registers != NULL)
				kKinds[i].registers(kKinds[i].kind);
			return kKinds[i].kind;
		}
	}
	fprintf(stderr, "no kind of card is called %s\n", name);
	exit(1);
}
