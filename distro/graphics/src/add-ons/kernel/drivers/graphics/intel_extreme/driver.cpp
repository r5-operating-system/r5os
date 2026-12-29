/*
 * Copyright 2006-2009, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */


#include "driver.h"
#include "device.h"
#include "lock.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "intel_gpu.h"
#include "r5_gpu_backend.h"
#include "r5_gpu_checks.h"

#include <driver_settings.h>
#include <intel_maker_screen.h>
// SPDX-SnippetEnd

#include <AGP.h>
#include <KernelExport.h>
#include <OS.h>
#include <PCI.h>
#include <SupportDefs.h>


#define TRACE_DRIVER
#ifdef TRACE_DRIVER
#	define TRACE(x...) dprintf("intel_extreme: " x)
#else
#	define TRACE(x) ;
#endif

#define ERROR(x...) dprintf("intel_extreme: " x)
#define CALLED(x...) TRACE("CALLED %s\n", __PRETTY_FUNCTION__)


#define MAX_CARDS 4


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
	{0x1912, INTEL_MODEL_SKY,  "Skylake GT2"}, //confirmed OK
	{0x1916, INTEL_MODEL_SKYM, "Skylake GT2"}, //confirmed native mode panel OK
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

int32 api_version = B_CUR_DRIVER_API_VERSION;

char* gDeviceNames[MAX_CARDS + 1];
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// I2b: the R5 GPU interface of the first device, /dev/gpu/intel_extreme/0
// (docs/design/INTEL-GPU-PLAN.md, intel_gpu_r5.cpp)
extern "C" void r5_gpu_init();
extern "C" void r5_gpu_uninit();
extern device_hooks gR5GpuHooks;
// GPU sensors design: the read-only sensor node next to the render node.
extern device_hooks gR5GpuSensorHooks;
extern "C" void r5_gpu_set_sensors(int on);
static const char* const kR5SensorName = "sensors/gpu/intel_extreme/0";
static bool sR5SensorNode = false;
static const char* sR5Published[MAX_CARDS + 3];
static char* sR5GpuName = NULL;
bool gIntelGpuNode = false;
// SPDX-SnippetEnd

intel_info* gDeviceInfo[MAX_CARDS];
pci_module_info* gPCI;
agp_gart_module_info* gGART;
mutex gLock;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static mutex sDriverLock = MUTEX_INITIALIZER("intel extreme driver");
static int32 sDriverUsers = 0;

static status_t find_cards();
static void forget_cards();
// SPDX-SnippetEnd


static status_t
get_next_intel_extreme(int32* _cookie, pci_info &info, uint32 &type)
{
	int32 index = *_cookie;

	// find devices

	for (; gPCI->get_nth_pci_info(index, &info) == B_OK; index++) {
		// check vendor
		if (info.vendor_id != VENDOR_ID_INTEL
			|| info.class_base != PCI_display
			|| (info.class_sub != PCI_vga && info.class_sub != PCI_display_other))
			continue;

		// check device
		for (uint32 i = 0; i < sizeof(kSupportedDevices)
				/ sizeof(kSupportedDevices[0]); i++) {
			if (info.device_id == kSupportedDevices[i].device_id) {
				type = i;
				*_cookie = index + 1;
				ERROR("%s: Intel gfx deviceID: 0x%04x\n", __func__, info.device_id);
				return B_OK;
			}
		}
	}

	return B_ENTRY_NOT_FOUND;
}


static enum pch_info
detect_intel_pch()
{
	pci_info info;

	// find devices
	for (int32 i = 0; gPCI->get_nth_pci_info(i, &info) == B_OK; i++) {
		// check vendor
		if (info.vendor_id != VENDOR_ID_INTEL
			|| info.class_base != PCI_bridge
			|| info.class_sub != PCI_isa) {
			continue;
		}

		// check device
		unsigned short id = info.device_id & INTEL_PCH_DEVICE_ID_MASK;
		ERROR("%s: Intel PCH deviceID: 0x%04x\n", __func__, info.device_id);
		switch(id) {
			case INTEL_PCH_IBX_DEVICE_ID:
				ERROR("%s: Found Ibex Peak PCH\n", __func__);
				return INTEL_PCH_IBX;
			case INTEL_PCH_CPT_DEVICE_ID:
				ERROR("%s: Found CougarPoint PCH\n", __func__);
				return INTEL_PCH_CPT;
			case INTEL_PCH_PPT_DEVICE_ID:
				ERROR("%s: Found PantherPoint PCH\n", __func__);
				return INTEL_PCH_CPT;
			case INTEL_PCH_LPT_DEVICE_ID:
			case INTEL_PCH_LPT_LP_DEVICE_ID:
				ERROR("%s: Found LynxPoint PCH\n", __func__);
				return INTEL_PCH_LPT;
			case INTEL_PCH_WPT_DEVICE_ID:
			case INTEL_PCH_WPT_LP_DEVICE_ID:
				ERROR("%s: Found WildcatPoint PCH\n", __func__);
				return INTEL_PCH_LPT;
			case INTEL_PCH_SPT_DEVICE_ID:
			case INTEL_PCH_SPT_LP_DEVICE_ID:
				ERROR("%s: Found SunrisePoint PCH\n", __func__);
				return INTEL_PCH_SPT;
			case INTEL_PCH_KBP_DEVICE_ID:
				ERROR("%s: Found Kaby Lake PCH\n", __func__);
				return INTEL_PCH_SPT;
			case INTEL_PCH_GMP_DEVICE_ID:
				ERROR("%s: Found Gemini Lake PCH\n", __func__);
				return INTEL_PCH_CNP;
			case INTEL_PCH_CNP_DEVICE_ID:
			case INTEL_PCH_CNP_LP_DEVICE_ID:
				ERROR("%s: Found Cannon Lake PCH\n", __func__);
				return INTEL_PCH_CNP;
			case INTEL_PCH_APL_LP_DEVICE_ID:
				ERROR("%s: Found Apollo Lake PCH\n", __func__);
				return INTEL_PCH_CNP;
			case INTEL_PCH_CMP_DEVICE_ID:
			case INTEL_PCH_CMP2_DEVICE_ID:
				ERROR("%s: Found Comet Lake PCH\n", __func__);
				return INTEL_PCH_CNP;
			case INTEL_PCH_CMP_V_DEVICE_ID:
				ERROR("%s: Found Comet Lake V PCH\n", __func__);
				return INTEL_PCH_SPT;
			case INTEL_PCH_ICP_DEVICE_ID:
			case INTEL_PCH_ICP2_DEVICE_ID:
				ERROR("%s: Found Ice Lake PCH\n", __func__);
				return INTEL_PCH_ICP;
			case INTEL_PCH_MCC_DEVICE_ID:
				ERROR("%s: Found Mule Creek Canyon PCH\n", __func__);
				return INTEL_PCH_MCC;
			case INTEL_PCH_TGP_DEVICE_ID:
			case INTEL_PCH_TGP2_DEVICE_ID:
				ERROR("%s: Found Tiger Lake PCH\n", __func__);
				return INTEL_PCH_TGP;
			case INTEL_PCH_JSP_DEVICE_ID:
				ERROR("%s: Found Jasper Lake PCH\n", __func__);
				return INTEL_PCH_JSP;
			case INTEL_PCH_ADP_DEVICE_ID:
			case INTEL_PCH_ADP2_DEVICE_ID:
			case INTEL_PCH_ADP3_DEVICE_ID:
			case INTEL_PCH_ADP4_DEVICE_ID:
			case INTEL_PCH_ADP5_DEVICE_ID:
				ERROR("%s: Found Alder Lake PCH\n", __func__);
				return INTEL_PCH_ADP;
		}
	}

	ERROR("%s: No PCH detected.\n", __func__);
	return INTEL_PCH_NONE;
}


extern "C" const char**
publish_devices(void)
{
	CALLED();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (sR5Published[0] != NULL)
		return sR5Published;
// SPDX-SnippetEnd
	return (const char**)gDeviceNames;
}


extern "C" status_t
init_hardware(void)
{
	CALLED();

	status_t status = get_module(B_PCI_MODULE_NAME,(module_info**)&gPCI);
	if (status != B_OK) {
		ERROR("pci module unavailable\n");
		return status;
	}

	int32 cookie = 0;
	uint32 type;
	pci_info info;
	status = get_next_intel_extreme(&cookie, info, type);

	put_module(B_PCI_MODULE_NAME);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (status == B_OK && (intel_driver_is_loaded(INTEL_SCREEN_DRIVER)
			|| intel_maker_screen_is_wanted())) {
		dprintf(DEVICE_NAME ": the card is for Intel's own driver, "
			INTEL_SCREEN_DRIVER "\n");
		return B_NOT_ALLOWED;
	}
// SPDX-SnippetEnd
	return status;
}


extern "C" status_t
init_driver(void)
{
	CALLED();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	status_t status = intel_driver_get();
	if (status != B_OK)
		return status;
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// No render node unless the first device is in the GPU table and
	// intel_kernel and gpu_render are on; "gpu false" is the opt-out, as on
	// radeon_hd. Both follow the device's row (r5_gpu_checks.h): on by
	// default only for a release-supported row, and no Intel row is one
	// yet, so both stay opt-in.
	{
		const intel_gpu_device* device
			= intel_gpu_find_device(gDeviceInfo[0]->pci->device_id);
		void* settings = load_driver_settings("intel_extreme");
		int optOut = settings != NULL
			&& !get_driver_boolean_parameter(settings, "gpu", true, true);
		bool kernel = intel_gpu_switch(settings,
			gDeviceInfo[0]->pci->device_id, "intel_kernel") != 0;
		bool sensors = settings == NULL
			|| get_driver_boolean_parameter(settings, "gpu_sensors", true,
				true);
		if (device != NULL) {
			r5_gpu_set_level(device->r5_level, optOut);
			int render = r5_gpu_switch_named(settings, "gpu_render");
			if (kernel && render && !optOut) {
				sR5GpuName = strdup("gpu/intel_extreme/0");
				if (sR5GpuName != NULL) {
					r5_gpu_init();
					int32 n = 0;
					for (; gDeviceNames[n] != NULL; n++)
						sR5Published[n] = gDeviceNames[n];
					sR5Published[n] = sR5GpuName;
					sR5Published[n + 1] = NULL;
					gIntelGpuNode = true;
					// The core counts the busy time only when it runs,
					// so the sensor node comes with the render node.
					r5_gpu_set_sensors(sensors ? 1 : 0);
					if (sensors) {
						sR5Published[n + 1] = kR5SensorName;
						sR5Published[n + 2] = NULL;
						sR5SensorNode = true;
					}
				}
			}
		}
		if (settings != NULL)
			unload_driver_settings(settings);
		if (kernel && !gIntelGpuNode) {
			dprintf("intel_kernel: no render node (%s)\n", device == NULL
				? "device not in the GPU table" : optOut ? "gpu false"
				: "gpu_render is not true");
		}
	}
// SPDX-SnippetEnd

	return B_OK;
}


extern "C" void
uninit_driver(void)
{
	CALLED();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (gIntelGpuNode)
		r5_gpu_uninit();
	gIntelGpuNode = false;
	sR5SensorNode = false;
	free(sR5GpuName);
	sR5GpuName = NULL;
	sR5Published[0] = NULL;

	intel_driver_put();
// SPDX-SnippetEnd
}


extern "C" device_hooks*
find_device(const char* name)
{
	CALLED();

	int index;
	for (index = 0; gDeviceNames[index] != NULL; index++) {
		if (!strcmp(name, gDeviceNames[index]))
			return &gDeviceHooks;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (sR5GpuName != NULL && !strcmp(name, sR5GpuName))
		return &gR5GpuHooks;
	if (sR5SensorNode && !strcmp(name, kR5SensorName))
		return &gR5GpuSensorHooks;
// SPDX-SnippetEnd

	return NULL;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2006-2009, Haiku, Inc.
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static status_t
find_cards()
{
	mutex_init(&gLock, "intel extreme ksync");

	// find the PCH device (if any)
	enum pch_info pchInfo = detect_intel_pch();

	// find devices

	int32 found = 0;

	for (int32 cookie = 0; found < MAX_CARDS;) {
		pci_info* info = (pci_info*)malloc(sizeof(pci_info));
		if (info == NULL)
			break;

		uint32 type;
		status_t status = get_next_intel_extreme(&cookie, *info, type);
		if (status < B_OK) {
			free(info);
			break;
		}

		// create device names & allocate device info structure

		char name[64];
		sprintf(name, "graphics/intel_extreme_%02x%02x%02x",
			info->bus, info->device,
			info->function);

		gDeviceNames[found] = strdup(name);
		if (gDeviceNames[found] == NULL) {
			free(info);
			break;
		}

		gDeviceInfo[found] = (intel_info*)malloc(sizeof(intel_info));
		if (gDeviceInfo[found] == NULL) {
			free(gDeviceNames[found]);
			free(info);
			break;
		}

		// initialize the structure for later use

		memset((void*)gDeviceInfo[found], 0, sizeof(intel_info));
		gDeviceInfo[found]->init_status = B_NO_INIT;
		gDeviceInfo[found]->vblank_sem = B_ERROR;
		gDeviceInfo[found]->shared_area = -1;
		mutex_init(&gDeviceInfo[found]->memory_lock, "intel extreme memory");
		B_INITIALIZE_SPINLOCK(&gDeviceInfo[found]->master_lock);
		gDeviceInfo[found]->id = found;
		gDeviceInfo[found]->pci = info;
		gDeviceInfo[found]->registers = info->u.h0.base_registers[0];
		gDeviceInfo[found]->device_identifier = kSupportedDevices[type].name;
		gDeviceInfo[found]->device_type = intel_device_model(info->device_id,
			kSupportedDevices[type].type);
		gDeviceInfo[found]->pch_info = pchInfo;

		dprintf(DEVICE_NAME ": (%" B_PRId32 ") %s, revision = 0x%x\n", found,
			kSupportedDevices[type].name, info->revision);

		found++;
	}

	gDeviceNames[found] = NULL;

	if (found == 0) {
		mutex_destroy(&gLock);
		return ENODEV;
	}

	return B_OK;
}


static void
forget_cards()
{
	mutex_destroy(&gLock);

	// free device related structures
	char* name;
	for (int32 index = 0; (name = gDeviceNames[index]) != NULL; index++) {
		mutex_destroy(&gDeviceInfo[index]->memory_lock);
		free(gDeviceInfo[index]->pci);
		free(gDeviceInfo[index]);
		free(name);
	}
}


/*!	The kernel may load this file for the module of intel_share.cpp before it
	asks for the driver, or the other way round. get_module() stays outside
	the lock: the kernel holds the lock of the modules when it gets here for
	the module.
*/
status_t
intel_driver_get()
{
	status_t status = get_module(B_PCI_MODULE_NAME, (module_info**)&gPCI);
	if (status != B_OK) {
		ERROR("pci module unavailable\n");
		return status;
	}
	status = get_module(B_AGP_GART_MODULE_NAME, (module_info**)&gGART);
	if (status != B_OK) {
		ERROR("AGP GART module unavailable\n");
		put_module(B_PCI_MODULE_NAME);
		return status;
	}

	mutex_lock(&sDriverLock);
	if (sDriverUsers == 0)
		status = find_cards();
	if (status == B_OK)
		sDriverUsers++;
	mutex_unlock(&sDriverLock);

	if (status != B_OK) {
		put_module(B_AGP_GART_MODULE_NAME);
		put_module(B_PCI_MODULE_NAME);
	}
	return status;
}


void
intel_driver_put()
{
	mutex_lock(&sDriverLock);
	if (--sDriverUsers == 0)
		forget_cards();
	mutex_unlock(&sDriverLock);

	put_module(B_AGP_GART_MODULE_NAME);
	put_module(B_PCI_MODULE_NAME);
}
// SPDX-SnippetEnd
