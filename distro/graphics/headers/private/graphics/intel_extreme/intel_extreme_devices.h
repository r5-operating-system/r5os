/*
 * Copyright 2006-2009, Haiku, Inc. All Rights Reserved.
 * Copyright 2026 R5 Operating System Contributors
 * Distributed under the terms of the MIT License.
 * SPDX-License-Identifier: MIT
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */
#ifndef INTEL_EXTREME_DEVICES_H
#define INTEL_EXTREME_DEVICES_H


/*!	The cards that intel_extreme knows. It was in driver.cpp; r5_screen.accelerant
	finds the name of a card with it.
*/


#include "intel_extreme.h"


// list of supported devices
const struct supported_device {
	uint32		device_id;
	int32		type;
	const char*	name;
} kSupportedDevices[] = {
	{0x3577, INTEL_GROUP_83x, "i830GM"},
	{0x2562, INTEL_GROUP_83x, "i845G"},

	{0x2572, INTEL_GROUP_85x, "i865G"},
	{0x3582, INTEL_GROUP_85x, "i855G"},
	{0x358e, INTEL_GROUP_85x, "i855G"},

	{0x2582, INTEL_MODEL_915, "i915G"},
	{0x258a, INTEL_MODEL_915, "i915"},
	{0x2592, INTEL_MODEL_915M, "i915GM"},
	{0x2792, INTEL_MODEL_915, "i910"},
	{0x2772, INTEL_MODEL_945, "i945G"},
	{0x27a2, INTEL_MODEL_945M, "i945GM"},
	{0x27ae, INTEL_MODEL_945M, "i945GME"},
	{0x2972, INTEL_MODEL_965, "i946G"},
	{0x2982, INTEL_MODEL_965, "G35"},
	{0x2992, INTEL_MODEL_965, "i965Q"},
	{0x29a2, INTEL_MODEL_965, "i965G"},
	{0x2a02, INTEL_MODEL_965M, "i965GM"},
	{0x2a12, INTEL_MODEL_965M, "i965GME"},
	{0x29b2, INTEL_MODEL_G33, "G33G"},
	{0x29c2, INTEL_MODEL_G33, "Q35G"},
	{0x29d2, INTEL_MODEL_G33, "Q33G"},

	{0x2a42, INTEL_MODEL_GM45, "GM45"},
	{0x2e02, INTEL_MODEL_G45, "IGD"},
	{0x2e12, INTEL_MODEL_G45, "Q45"},
	{0x2e22, INTEL_MODEL_G45, "G45"},
	{0x2e32, INTEL_MODEL_G45, "G41"},
	{0x2e42, INTEL_MODEL_G45, "B43"},
	{0x2e92, INTEL_MODEL_G45, "B43"},

	{0xa001, INTEL_MODEL_PINE, "Atom D4xx"},
	{0xa002, INTEL_MODEL_PINE, "Atom D5xx"},
	{0xa011, INTEL_MODEL_PINEM, "Atom N4xx"},
	{0xa012, INTEL_MODEL_PINEM, "Atom N5xx"},

	{0x0042, INTEL_MODEL_ILKG, "IronLake Desktop"},
	{0x0046, INTEL_MODEL_ILKGM, "IronLake Mobile"},
	{0x0046, INTEL_MODEL_ILKGM, "IronLake Mobile"},
	{0x0046, INTEL_MODEL_ILKGM, "IronLake Mobile"},

	{0x0102, INTEL_MODEL_SNBG, "SandyBridge Desktop GT1"},
	{0x0112, INTEL_MODEL_SNBG, "SandyBridge Desktop GT2"},
	{0x0122, INTEL_MODEL_SNBG, "SandyBridge Desktop GT2+"},
	{0x0106, INTEL_MODEL_SNBGM, "SandyBridge Mobile GT1"},
	{0x0116, INTEL_MODEL_SNBGM, "SandyBridge Mobile GT2"},
	{0x0126, INTEL_MODEL_SNBGM, "SandyBridge Mobile GT2+"},
	{0x010a, INTEL_MODEL_SNBGS, "SandyBridge Server"},

	{0x0152, INTEL_MODEL_IVBG, "IvyBridge Desktop GT1"},
	{0x0162, INTEL_MODEL_IVBG, "IvyBridge Desktop GT2"},
	{0x0156, INTEL_MODEL_IVBGM, "IvyBridge Mobile GT1"},
	{0x0166, INTEL_MODEL_IVBGM, "IvyBridge Mobile GT2"},
	{0x0152, INTEL_MODEL_IVBGS, "IvyBridge Server"},
	{0x015a, INTEL_MODEL_IVBGS, "IvyBridge Server GT1"},
	{0x016a, INTEL_MODEL_IVBGS, "IvyBridge Server GT2"},

	{0x0a06, INTEL_MODEL_HASM, "Haswell ULT GT1 Mobile"},
	{0x0412, INTEL_MODEL_HAS, "Haswell GT2 Desktop"},
	{0x041a, INTEL_MODEL_HAS, "Haswell GT2 Server"},
	{0x0416, INTEL_MODEL_HASM, "Haswell GT2 Mobile"},
	{0x0a16, INTEL_MODEL_HASM, "Haswell ULT GT2 Mobile"},
	{0x0a2e, INTEL_MODEL_HASM, "Haswell ULT GT3 Mobile"},
	{0x0d26, INTEL_MODEL_HASM, "Haswell CRW GT3 Mobile"},

#if 0
	{0x0f30, INTEL_MODEL_VLVM, "ValleyView Mobile"},
	{0x0f31, INTEL_MODEL_VLVM, "ValleyView Mobile"},
	{0x0f32, INTEL_MODEL_VLVM, "ValleyView Mobile"},
	{0x0f33, INTEL_MODEL_VLVM, "ValleyView Mobile"},

	{0x22b1, INTEL_MODEL_CHVM, "Braswell GT1"},
#endif

	{0x1606, INTEL_MODEL_BDWM, "Broadwell GT1 ULT"},
	{0x160b, INTEL_MODEL_BDWM, "Broadwell GT1 Iris"},
	{0x160e, INTEL_MODEL_BDWM, "Broadwell GT1 ULX"},
	{0x1602, INTEL_MODEL_BDWM, "Broadwell GT1 ULT"},
	{0x160a, INTEL_MODEL_BDWS, "Broadwell GT1 Server"},
	{0x160d, INTEL_MODEL_BDW,  "Broadwell GT1 Workstation"},
	{0x1616, INTEL_MODEL_BDWM, "Broadwell GT2 ULT"},
	{0x161b, INTEL_MODEL_BDWM, "Broadwell GT2 ULT"},
	{0x161e, INTEL_MODEL_BDWM, "Broadwell GT2 ULX"},
	{0x1612, INTEL_MODEL_BDWM, "Broadwell GT2 Halo"},
	{0x161a, INTEL_MODEL_BDWS, "Broadwell GT2 Server"},
	{0x161d, INTEL_MODEL_BDW,  "Broadwell GT2 Workstation"},
	{0x1626, INTEL_MODEL_BDWM, "Broadwell GT3 ULT"},
	{0x162b, INTEL_MODEL_BDWM, "Broadwell GT3 Iris"},
	{0x162e, INTEL_MODEL_BDWM, "Broadwell GT3 ULX"},
	{0x1622, INTEL_MODEL_BDWM, "Broadwell GT3 ULT"},
	{0x162a, INTEL_MODEL_BDWS, "Broadwell GT3 Server"},
	{0x162d, INTEL_MODEL_BDW,  "Broadwell GT3 Workstation"},

	{0x1902, INTEL_MODEL_SKY,  "Skylake GT1"},
	{0x1906, INTEL_MODEL_SKYM, "Skylake GT1"},
	{0x190a, INTEL_MODEL_SKYS, "Skylake GT1"},
	{0x190b, INTEL_MODEL_SKY,  "Skylake GT1"},
	{0x190e, INTEL_MODEL_SKYM, "Skylake GT1"},
	{0x1912, INTEL_MODEL_SKY,  "Skylake GT2"}, // confirmed OK
	{0x1916, INTEL_MODEL_SKYM, "Skylake GT2"}, // confirmed native mode panel OK
	{0x191a, INTEL_MODEL_SKYS, "Skylake GT2"},
	{0x191b, INTEL_MODEL_SKY,  "Skylake GT2"},
	{0x191d, INTEL_MODEL_SKY,  "Skylake GT2"},
	{0x191e, INTEL_MODEL_SKYM, "Skylake GT2"},
	{0x1921, INTEL_MODEL_SKYM, "Skylake GT2F"},
	{0x1926, INTEL_MODEL_SKYM, "Skylake GT3"},
	{0x192a, INTEL_MODEL_SKYS, "Skylake GT3"},
	{0x192b, INTEL_MODEL_SKY,  "Skylake GT3"},

	{0x5a84, INTEL_MODEL_KBYM, "Apollo Lake GT1.5"},
	{0x5a85, INTEL_MODEL_KBYM, "Apollo Lake GT1"},

	{0x5906, INTEL_MODEL_KBY,  "Kabylake ULT GT1"},
	{0x5902, INTEL_MODEL_KBY,  "Kabylake DT GT1"},
	{0x5916, INTEL_MODEL_KBYM, "Kabylake ULT GT2"},
	{0x5921, INTEL_MODEL_KBYM, "Kabylake ULT GT2F"},
	{0x591c, INTEL_MODEL_KBY,  "Kabylake ULX GT2"},
	{0x591e, INTEL_MODEL_KBY,  "Kabylake ULX GT2"},
	{0x5912, INTEL_MODEL_KBY,  "Kabylake DT GT2"},
	{0x5917, INTEL_MODEL_KBYM, "Kabylake Mobile GT2"},
	{0x591b, INTEL_MODEL_KBYM, "Kabylake Halo GT2"},
	{0x591d, INTEL_MODEL_KBY,  "Kabylake WKS GT2"},
	{0x5926, INTEL_MODEL_KBYM,  "Kabylake ULT GT3"},
	{0x5927, INTEL_MODEL_KBY,  "Kabylake ULT GT3"},

	{0x3185, INTEL_MODEL_KBYM, "GeminiLake GT1"},	// Same device id for desktop and mobile.
	{0x3184, INTEL_MODEL_KBYM, "GeminiLake GT1.5"},	// Same device id for desktop and mobile.

	{0x3e90, INTEL_MODEL_CFL,  "CoffeeLake GT1"},
	{0x3e93, INTEL_MODEL_CFL,  "CoffeeLake GT1"},
	{0x3e91, INTEL_MODEL_CFL,  "CoffeeLake GT2"},
	{0x3e92, INTEL_MODEL_CFL,  "CoffeeLake GT2"},
	{0x3e96, INTEL_MODEL_CFL,  "CoffeeLake GT2"},
	{0x3e98, INTEL_MODEL_CFL,  "CoffeeLake GT2"},
	{0x3e9a, INTEL_MODEL_CFL,  "CoffeeLake GT2"},
	{0x3e9b, INTEL_MODEL_CFLM, "CoffeeLake Halo GT2"},
	{0x3eab, INTEL_MODEL_CFLM, "CoffeeLake Halo GT2"},
	{0x3ea5, INTEL_MODEL_CFL,  "CoffeeLake GT3"},
	{0x3ea6, INTEL_MODEL_CFL,  "CoffeeLake GT3"},

	{0x8a56, INTEL_MODEL_CFLM, "IceLake GT1"},
	{0x8a5c, INTEL_MODEL_CFLM, "IceLake GT1.5"},
	{0x8a5a, INTEL_MODEL_CFLM, "IceLake GT1.5"},
	{0x8a51, INTEL_MODEL_CFLM, "IceLake GT2"},
	{0x8a52, INTEL_MODEL_CFLM, "IceLake GT2"},
	{0x8a53, INTEL_MODEL_CFLM, "IceLake GT2"},

	{0x9ba4, INTEL_MODEL_CML,	"CometLake GT1"},
	{0x9ba8, INTEL_MODEL_CML,	"CometLake GT1"},
	{0x9b21, INTEL_MODEL_CMLM,	"CometLake U GT1"},
	{0x9baa, INTEL_MODEL_CMLM,	"CometLake U GT1"},
	{0x9bc4, INTEL_MODEL_CML,	"CometLake GT2"},
	{0x9bc5, INTEL_MODEL_CML,	"CometLake GT2"},
	{0x9bc6, INTEL_MODEL_CML,	"CometLake GT2"},
	{0x9bc8, INTEL_MODEL_CML,	"CometLake GT2"},
	{0x9be6, INTEL_MODEL_CML,	"CometLake GT2"},
	{0x9bf6, INTEL_MODEL_CML,	"CometLake GT2"},
	{0x9b41, INTEL_MODEL_CMLM,	"CometLake U GT2"},
	{0x9bca, INTEL_MODEL_CMLM,	"CometLake U GT2"},
	{0x9bcc, INTEL_MODEL_CMLM,	"CometLake U GT2"},

	{0x4e55, INTEL_MODEL_JSL,	"JasperLake"},
	{0x4e61, INTEL_MODEL_JSL,	"JasperLake"},
	{0x4e71, INTEL_MODEL_JSLM,	"JasperLake"},

	{0x9a49, INTEL_MODEL_TGLM,	"TigerLake"},
	{0x9a78, INTEL_MODEL_TGLM,	"TigerLake"},
	{0x9a40, INTEL_MODEL_TGLM,	"TigerLake"},
	{0x9a60, INTEL_MODEL_TGLM,	"TigerLake"},
	{0x9a68, INTEL_MODEL_TGLM,	"TigerLake"},
	{0x9a70, INTEL_MODEL_TGLM,	"TigerLake"},

	{0x46a6, INTEL_MODEL_ALDM,  "Alder Lake-P GT2"},
	{0x46d1, INTEL_MODEL_ALDM,  "Alder Lake-N"},
#if 0
	{0x46a8, INTEL_MODEL_ALDM,  "Alder Lake-UP3 GT2"},
#endif

};


#endif	/* INTEL_EXTREME_DEVICES_H */
