/*
 * Copyright 2006-2009, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */


#include "driver.h"
#include "device.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "intel_extreme_devices.h"
// SPDX-SnippetEnd
#include "lock.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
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


int32 api_version = B_CUR_DRIVER_API_VERSION;

char* gDeviceNames[MAX_CARDS + 1];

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
	if (status == B_OK && intel_card_is_for_screen_driver()) {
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

	return B_OK;
}


extern "C" void
uninit_driver(void)
{
	CALLED();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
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
