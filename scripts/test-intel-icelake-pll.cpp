/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * IceLakePLL.h: the link rate that the firmware set, read back from the PLL
 * registers. The register values are those that Linux 6.18 writes for each
 * DisplayPort rate (intel_dpll_mgr.c, icl_dp_combo_pll_24MHz_values[] and
 * icl_dp_combo_pll_19_2MHz_values[]). Nothing here ran on an Ice Lake.
 */
#include <map>
#include <stdio.h>

#include "intel_host.h"

static std::map<uint32, uint32> sRegisters;

static inline uint32
read32(uint32 reg)
{
	return sRegisters[reg];
}

#include "../distro/graphics/src/add-ons/accelerants/intel_extreme/IceLakePLL.h"


static int sFailures = 0;
#define CHECK(x) \
	do { \
		if (!(x)) { \
			printf("FAIL line %d: %s\n", __LINE__, #x); \
			sFailures++; \
		} \
	} while (0)

struct pll_values {
	uint32	rate;
	uint32	integer, fraction;
	uint32	pdiv, kdiv, qdivMode, qdivRatio;
};
static const pll_values k24MHz[] = {
	{540000, 0x151, 0x4000, 2, 1, 0, 0}, {270000, 0x151, 0x4000, 2, 2, 0, 0},
	{162000, 0x151, 0x4000, 4, 2, 0, 0}, {324000, 0x151, 0x4000, 4, 1, 0, 0},
	{216000, 0x168, 0, 1, 2, 1, 2}, {432000, 0x168, 0, 1, 2, 0, 0},
	{648000, 0x195, 0, 2, 1, 0, 0}, {810000, 0x151, 0x4000, 1, 1, 0, 0},
};
static const pll_values k19MHz[] = {
	{540000, 0x1a5, 0x7000, 2, 1, 0, 0}, {270000, 0x1a5, 0x7000, 2, 2, 0, 0},
	{162000, 0x1a5, 0x7000, 4, 2, 0, 0}, {324000, 0x1a5, 0x7000, 4, 1, 0, 0},
	{216000, 0x1c2, 0, 1, 2, 1, 2}, {432000, 0x1c2, 0, 1, 2, 0, 0},
	{648000, 0x1fa, 0x2000, 2, 1, 0, 0}, {810000, 0x1a5, 0x7000, 1, 1, 0, 0},
};


/* The firmware's side: this PLL on, with these values. */
static void
set_pll(int pll, const pll_values& values)
{
	const uint32 base = pll == 0 ? 0x164000 : 0x164080;
	sRegisters[pll == 0 ? 0x46010 : 0x46014] = 0xcc000000;
	sRegisters[base] = values.fraction << 10 | values.integer;
	sRegisters[base + 4] = values.qdivRatio << 10 | values.qdivMode << 9
		| values.kdiv << 6 | values.pdiv << 2 | 3;
}


int
main()
{
	for (int port = 0; port < 2; port++) {
		const port_index index = port == 0 ? INTEL_PORT_A : INTEL_PORT_B;
		for (int pll = 0; pll < 2; pll++) {
			for (uint32 reference : {24000, 19200, 38400}) {
				for (const pll_values& values
						: reference == 24000 ? k24MHz : k19MHz) {
					sRegisters.clear();
					/* the other port and the other PLL say something else */
					set_pll(1 - pll, reference == 24000 ? k24MHz[
						values.rate == 270000 ? 0 : 1] : k19MHz[
						values.rate == 270000 ? 0 : 1]);
					set_pll(pll, values);
					sRegisters[0x164280] = pll << (port * 2)
						| (1 - pll) << ((1 - port) * 2);
					CHECK(ice_lake_link_rate(index, reference) == values.rate);
				}
			}
		}
	}

	/* what is not known gives 0, so that the firmware's values stay */
	sRegisters.clear();
	CHECK(ice_lake_link_rate(INTEL_PORT_A, 24000) == 0);
	set_pll(0, k24MHz[0]);
	CHECK(ice_lake_link_rate(INTEL_PORT_A, 24000) == 540000);
	for (int port = INTEL_PORT_C; port <= INTEL_PORT_F; port++)
		CHECK(ice_lake_link_rate((port_index)port, 24000) == 0);
	sRegisters[0x46010] &= 0x7fffffff;
	CHECK(ice_lake_link_rate(INTEL_PORT_A, 24000) == 0);
	set_pll(0, k24MHz[0]);
	for (uint32 pll = 2; pll < 4; pll++) {
		sRegisters[0x164280] = pll;
		CHECK(ice_lake_link_rate(INTEL_PORT_A, 24000) == 0);
	}
	sRegisters[0x164280] = 0;
	sRegisters[0x164004] = 0;
	CHECK(ice_lake_link_rate(INTEL_PORT_A, 24000) == 0);
	sRegisters[0x164004] = 1 << 2;				/* no K divider */
	CHECK(ice_lake_link_rate(INTEL_PORT_A, 24000) == 0);
	sRegisters[0x164004] = 1 << 9 | 1 << 6 | 1 << 2;	/* Q divider of 0 */
	CHECK(ice_lake_link_rate(INTEL_PORT_A, 24000) == 0);
	/* HDMI at 1920 x 1080: 148.5 MHz is no DisplayPort rate */
	set_pll(0, {148500, 0x173, 0x2000, 2, 2, 1, 2});
	CHECK(ice_lake_pll_clock(sRegisters[0x164000], sRegisters[0x164004], 24000)
		== 148500);
	CHECK(ice_lake_link_rate(INTEL_PORT_A, 24000) == 0);
	/* registers that read all ones */
	for (uint32 reg : {0x46010, 0x46014, 0x164000, 0x164004, 0x164080,
			0x164084, 0x164280})
		sRegisters[reg] = ~0u;
	CHECK(ice_lake_link_rate(INTEL_PORT_A, 24000) == 0);
	CHECK(ice_lake_link_rate(INTEL_PORT_B, 24000) == 0);

	if (sFailures != 0) {
		printf("test-intel-icelake-pll: %d checks failed\n", sFailures);
		return 1;
	}
	printf("test-intel-icelake-pll: all passed\n");
	return 0;
}
