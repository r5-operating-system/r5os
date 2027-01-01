/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * For which cards a maker's own driver is on without a setting (r5_gpu_maker.h, with
 * the numbers of r5_gpu_cards.h). From the root of the repository:
 *
 *   g++ -std=c++17 -Wall -Wextra -Werror -Iscripts/start-host \
 *     -Idistro/graphics/headers/private/r5gpu scripts/test-gpu-maker.cpp \
 *     -o /tmp/test-gpu-maker && /tmp/test-gpu-maker
 */

#include "r5_gpu_maker.h"

#include <stdio.h>


static int sFailed = 0;
static int sCases = 0;

#define CHECK(condition) \
	do { \
		sCases++; \
		if (!(condition)) { \
			sFailed++; \
			fprintf(stderr, "fail gpu maker line %d: %s\n", __LINE__, #condition); \
		} \
	} while (0)


struct Expected {
	uint16		vendor;
	uint16		device;
	uint8		family;
	bool		on;
	bool		video;
};

static const Expected kExpected[] = {
	// the two that ran on a real computer
	{ 0x1002, 0x15e7, R5_GPU_AMD_RENOIR, true, true },
	{ 0x8086, 0x9b41, R5_GPU_INTEL_CML, true, true },

	{ 0x1002, 0x6798, R5_GPU_AMD_TAHITI, true, false },
	{ 0x1002, 0x6818, R5_GPU_AMD_PITCAIRN, true, false },
	{ 0x1002, 0x683f, R5_GPU_AMD_VERDE, true, false },
	{ 0x1002, 0x6610, R5_GPU_AMD_OLAND, true, false },
	{ 0x1002, 0x6660, R5_GPU_AMD_HAINAN, true, false },
	{ 0x1002, 0x6649, R5_GPU_AMD_BONAIRE, true, false },
	{ 0x1002, 0x67b0, R5_GPU_AMD_HAWAII, true, false },
	{ 0x1002, 0x130f, R5_GPU_AMD_KAVERI, true, false },
	{ 0x1002, 0x9830, R5_GPU_AMD_KABINI, true, false },
	{ 0x1002, 0x9850, R5_GPU_AMD_MULLINS, true, false },
	{ 0x1002, 0x6900, R5_GPU_AMD_TOPAZ, true, false },
	{ 0x1002, 0x6938, R5_GPU_AMD_TONGA, true, false },
	{ 0x1002, 0x7300, R5_GPU_AMD_FIJI, true, false },
	{ 0x1002, 0x9874, R5_GPU_AMD_CARRIZO, true, false },
	{ 0x1002, 0x98e4, R5_GPU_AMD_STONEY, true, false },
	{ 0x1002, 0x67df, R5_GPU_AMD_POLARIS10, true, false },
	{ 0x1002, 0x67ef, R5_GPU_AMD_POLARIS11, true, false },
	{ 0x1002, 0x699f, R5_GPU_AMD_POLARIS12, true, false },
	{ 0x1002, 0x694c, R5_GPU_AMD_VEGAM, true, false },
	{ 0x1002, 0x687f, R5_GPU_AMD_VEGA10, true, false },
	{ 0x1002, 0x69af, R5_GPU_AMD_VEGA12, true, false },
	{ 0x1002, 0x66af, R5_GPU_AMD_VEGA20, true, false },
	{ 0x1002, 0x15dd, R5_GPU_AMD_RAVEN, true, false },
	{ 0x1002, 0x1636, R5_GPU_AMD_RENOIR, true, true },
	{ 0x1002, 0x731f, R5_GPU_AMD_NAVI10, true, true },
	{ 0x1002, 0x7360, R5_GPU_AMD_NAVI12, true, true },
	{ 0x1002, 0x7340, R5_GPU_AMD_NAVI14, true, true },
	{ 0x1002, 0x13fe, R5_GPU_AMD_CYAN_SKILLFISH2, true, true },
	{ 0x1002, 0x73bf, R5_GPU_AMD_SIENNA_CICHLID, true, true },
	{ 0x1002, 0x73df, R5_GPU_AMD_NAVY_FLOUNDER, true, true },
	{ 0x1002, 0x73ff, R5_GPU_AMD_DIMGREY_CAVEFISH, true, true },
	{ 0x1002, 0x743f, R5_GPU_AMD_BEIGE_GOBY, true, true },
	{ 0x1002, 0x1681, R5_GPU_AMD_YELLOW_CARP, true, true },
	// Navi 31, Strix and Navi 48 have no number in amdgpu
	{ 0x1002, 0x744c, R5_GPU_AMD_DISCOVERY, true, true },
	{ 0x1002, 0x150e, R5_GPU_AMD_DISCOVERY, true, true },
	{ 0x1002, 0x7550, R5_GPU_AMD_DISCOVERY, true, true },
	{ 0x8086, 0x1916, R5_GPU_INTEL_SKL, true, true },
	{ 0x8086, 0x5a85, R5_GPU_INTEL_BXT, true, true },
	{ 0x8086, 0x3185, R5_GPU_INTEL_GLK, true, true },
	{ 0x8086, 0x5916, R5_GPU_INTEL_KBL, true, true },
	{ 0x8086, 0x3e92, R5_GPU_INTEL_CFL, true, true },
	{ 0x8086, 0x8a52, R5_GPU_INTEL_ICL, true, true },
	{ 0x8086, 0x4e55, R5_GPU_INTEL_JSL, true, true },
	{ 0x8086, 0x9a49, R5_GPU_INTEL_TGL, true, true },
	{ 0x8086, 0x46a6, R5_GPU_INTEL_ADL_P, true, true },

	// models of those families without a row in intel_extreme or intel_gart
	{ 0x8086, 0x8a50, R5_GPU_INTEL_ICL, false, false },
	{ 0x8086, 0x46a8, R5_GPU_INTEL_ADL_P, false, false },
	{ 0x8086, 0x1932, R5_GPU_INTEL_SKL, false, false },

	{ 0x1002, 0x9802, R5_GPU_AMD_BEFORE_GCN, false, false },
	{ 0x1002, 0x9513, R5_GPU_AMD_ONLY_RADEON_HD, false, false },
	{ 0x1002, 0x13f9, R5_GPU_AMD_CYAN_SKILLFISH, false, false },
	{ 0x1002, 0x7408, R5_GPU_AMD_ALDEBARAN, false, false },
	{ 0x1002, 0x738c, R5_GPU_AMD_ARCTURUS, false, false },
	{ 0x8086, 0x3577, R5_GPU_INTEL_I830, false, false },
	{ 0x8086, 0x2562, R5_GPU_INTEL_I845G, false, false },
	{ 0x8086, 0x3582, R5_GPU_INTEL_I85X, false, false },
	{ 0x8086, 0x2572, R5_GPU_INTEL_I865G, false, false },
	{ 0x8086, 0x2582, R5_GPU_INTEL_I915G, false, false },
	{ 0x8086, 0x2592, R5_GPU_INTEL_I915GM, false, false },
	{ 0x8086, 0x2772, R5_GPU_INTEL_I945G, false, false },
	{ 0x8086, 0x27a2, R5_GPU_INTEL_I945GM, false, false },
	{ 0x8086, 0x29a2, R5_GPU_INTEL_I965G, false, false },
	{ 0x8086, 0x29c2, R5_GPU_INTEL_G33, false, false },
	{ 0x8086, 0x2a02, R5_GPU_INTEL_I965GM, false, false },
	{ 0x8086, 0x2a42, R5_GPU_INTEL_GM45, false, false },
	{ 0x8086, 0x2e22, R5_GPU_INTEL_G45, false, false },
	{ 0x8086, 0xa001, R5_GPU_INTEL_PNV, false, false },
	{ 0x8086, 0x0046, R5_GPU_INTEL_ILK, false, false },
	{ 0x8086, 0x0116, R5_GPU_INTEL_SNB, false, false },
	{ 0x8086, 0x0166, R5_GPU_INTEL_IVB, false, false },
	{ 0x8086, 0x0a16, R5_GPU_INTEL_HSW, false, false },
	{ 0x8086, 0x0f31, R5_GPU_INTEL_VLV, false, false },
	{ 0x8086, 0x1616, R5_GPU_INTEL_BDW, false, false },
	{ 0x8086, 0x22b1, R5_GPU_INTEL_CHV, false, false },
	{ 0x8086, 0x4555, R5_GPU_INTEL_EHL, false, false },
	{ 0x8086, 0x4c8a, R5_GPU_INTEL_RKL, false, false },
	{ 0x8086, 0x4680, R5_GPU_INTEL_ADL_S, false, false },
	{ 0x8086, 0x4905, R5_GPU_INTEL_DG1, false, false },
	{ 0x8086, 0x56a0, R5_GPU_INTEL_DG2, false, false },
	{ 0x8086, 0x56c0, R5_GPU_INTEL_ATS, false, false },
	{ 0x8086, 0x7d55, R5_GPU_INTEL_MTL, false, false },
	// Lunar Lake, Arc B, Panther Lake: only xe knows them
	{ 0x8086, 0x64a0, R5_GPU_FAMILY_UNKNOWN, false, false },
	{ 0x8086, 0xe20b, R5_GPU_FAMILY_UNKNOWN, false, false },
	{ 0x8086, 0xb080, R5_GPU_FAMILY_UNKNOWN, false, false },
	{ 0x8086, 0xffff, R5_GPU_FAMILY_UNKNOWN, false, false },
	{ 0x10de, 0x2684, R5_GPU_FAMILY_UNKNOWN, false, false },
	// the number of an AMD card with another maker
	{ 0x10de, 0x15e7, R5_GPU_FAMILY_UNKNOWN, false, false },
};


int
main()
{
	const uint8 kDisplay = 3;
	bool families[256] = {};
	for (const Expected& card : kExpected) {
		families[r5_gpu_maker_family(card.vendor, card.device)] = true;
		const bool right = r5_gpu_maker_family(card.vendor, card.device) == card.family
			&& r5_gpu_maker_is_default(card.vendor, card.device) == card.on
			&& r5_gpu_maker_takes(card.vendor, card.device, kDisplay, 0) == card.on
			&& r5_gpu_maker_has_video(card.vendor, card.device) == card.video;
		if (!right)
			fprintf(stderr, "%04x:%04x\n", card.vendor, card.device);
		CHECK(right);
	}

	// a family that Linux adds has to be looked at here too
	for (const r5_gpu_card& card : kR5GpuCards) {
		if (!families[card.family]) {
			fprintf(stderr, "%04x:%04x is of a family that is not tested\n", card.vendor,
				card.device);
			families[card.family] = true;
			CHECK(false);
		}
	}

	// a 3D card without a screen has to be in the table; other classes are never taken
	CHECK(r5_gpu_maker_takes(0x1002, 0x6900, kDisplay, 0x80));
	CHECK(r5_gpu_maker_takes(0x1002, 0x6900, kDisplay, 0x02));
	CHECK(r5_gpu_maker_takes(0x1002, 0x744c, kDisplay, 0x80));
	CHECK(!r5_gpu_maker_takes(0x1002, 0x744c, kDisplay, 0x02));
	CHECK(!r5_gpu_maker_takes(0x1002, 0x744c, 0x12, 0x00));
	CHECK(!r5_gpu_maker_takes(0x1002, 0x15e7, 0x04, 0x03));

	if (sFailed == 0)
		printf("ok gpu maker %d cases\n", sCases);
	return sFailed == 0 ? 0 : 1;
}
