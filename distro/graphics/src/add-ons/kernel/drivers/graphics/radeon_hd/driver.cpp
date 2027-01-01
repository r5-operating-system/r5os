/*
 * Copyright (c) 2002, Thomas Kurschel
 * Copyright 2004-2016 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Thomas Kurschel
 *		Clemens Zeidler, <haiku@clemens-zeidler.de>
 *		Alexander von Gluck IV, kallisti5@unixzen.com
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */



#include "driver.h"
#include "device.h"
#include "lock.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "radeon_hd_devices.h"
// SPDX-SnippetEnd

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include <AGP.h>
#include <KernelExport.h>
#include <OS.h>
#include <PCI.h>
#include <SupportDefs.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <driver_settings.h>

#include "r5_gpu.h"
#include "r5_gpu_checks.h"
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "r5_gpu_maker.h"
// SPDX-SnippetEnd

extern "C" void r5_gpu_init();
extern "C" void r5_gpu_uninit();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
extern "C" void r5_gpu_sleep_unregister();
extern "C" void r5_gpu_set_level(uint32_t level, int optOut);
extern "C" int r5_gpu_switch_named(void* settings, const char* name);
// SPDX-SnippetEnd


#define TRACE_DRIVER
#ifdef TRACE_DRIVER
#	define TRACE(x...) dprintf("radeon_hd: " x)
#else
#	define TRACE(x...) ;
#endif

#define ERROR(x...) dprintf("radeon_hd: " x)

#define MAX_CARDS 1


int32 api_version = B_CUR_DRIVER_API_VERSION;


char* gDeviceNames[MAX_CARDS + 1];
radeon_info* gDeviceInfo[MAX_CARDS];
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static char* sR5GpuName = NULL;
static const char* sR5Published[4];
extern device_hooks gR5GpuHooks;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/* GPU sensors design: the read-only sensor node of the first device. */
static const char* const kR5SensorName = "sensors/gpu/radeon_hd/0";
static bool sR5SensorNode = false;
extern device_hooks gR5GpuSensorHooks;
extern "C" void r5_gpu_set_sensors(int on);
// SPDX-SnippetEnd
pci_module_info* gPCI;
mutex gLock;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static bool
radeon_hd_pci_class(const pci_info& info)
{
	if (info.vendor_id != VENDOR_ID_ATI)
		return false;

	// Linux CHIP_IP_DISCOVERY matches these three classes. 0x80 is
	// PCI_CLASS_DISPLAY_OTHER. 0x12 is PCI_CLASS_ACCELERATOR_PROCESSING.
	if (info.class_base == PCI_display
		&& (info.class_sub == PCI_vga || info.class_sub == 0x80))
		return true;
	if (info.class_base == 0x12 && info.class_sub == 0x00)
		return true;
	return false;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static bool
radeon_hd_family_untested(uint16 chipsetID)
{
	return chipsetID >= RADEON_TONGA && chipsetID <= RADEON_VEGA20;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	A card on which AMD's own driver, amd_gpu, is on without a setting. This driver
	never takes it, also when the other one does not start (r5_gpu_maker.h).
*/
static bool
is_for_maker(const pci_info& info)
{
	return info.vendor_id == 0x1002 && r5_gpu_maker_takes(info.vendor_id,
		info.device_id, info.class_base, info.class_sub);
}


/*!	Whether this computer has one. The paths for programs, gpu/radeon_hd/0 and the
	one for sensors, are then those of amd_gpu.
*/
static bool
maker_has_a_card()
{
	pci_info info;
	for (int32 i = 0; gPCI->get_nth_pci_info(i, &info) == B_OK; i++) {
		if (is_for_maker(info))
			return true;
	}
	return false;
}
// SPDX-SnippetEnd


static status_t
get_next_radeon_hd(int32* _cookie, pci_info &info, uint32 &type)
{
	int32 index = *_cookie;

	// find devices

	for (; gPCI->get_nth_pci_info(index, &info) == B_OK; index++) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// VGA, display-other, or a processing accelerator. The zero row
		// is the IP-discovery fallback, not a real PCI ID.
		if (!radeon_hd_pci_class(info) || is_for_maker(info))
			continue;

		uint32 discovery = ~(uint32)0;
		bool skipped = false;
		for (uint32 i = 0; i < sizeof(kSupportedDevices)
				/ sizeof(kSupportedDevices[0]); i++) {
			if (kSupportedDevices[i].pciID == 0) {
				discovery = i;
				continue;
			}
			if (info.device_id == kSupportedDevices[i].pciID) {
				if (radeon_hd_family_untested(
						kSupportedDevices[i].chipsetID)) {
					dprintf(DEVICE_NAME ": 1002:%04x %s is not claimed,"
						" this family is untested\n", info.device_id,
						kSupportedDevices[i].deviceName);
					skipped = true;
					break;
				}
				type = i;
				*_cookie = index + 1;
				return B_OK;
			}
		}

		if (skipped)
			continue;

		if (discovery != ~(uint32)0) {
			type = discovery;
			*_cookie = index + 1;
			return B_OK;
		}
// SPDX-SnippetEnd
	}

	return B_ENTRY_NOT_FOUND;
}


extern "C" const char**
publish_devices(void)
{
	TRACE("%s\n", __func__);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (sR5Published[0] != NULL)
		return sR5Published;
// SPDX-SnippetEnd
	return (const char**)gDeviceNames;
}


extern "C" status_t
init_hardware(void)
{
	TRACE("%s\n", __func__);

	status_t status = get_module(B_PCI_MODULE_NAME, (module_info**)&gPCI);
	if (status != B_OK) {
		ERROR("%s: ERROR: pci module unavailable\n", __func__);
		return status;
	}

	int32 cookie = 0;
	uint32 type;
	pci_info info;
	status = get_next_radeon_hd(&cookie, info, type);

	put_module(B_PCI_MODULE_NAME);
	return status;
}


extern "C" status_t
init_driver(void)
{
	TRACE("%s\n", __func__);

	status_t status = get_module(B_PCI_MODULE_NAME, (module_info**)&gPCI);
	if (status != B_OK) {
		ERROR("%s: ERROR: pci module unavailable\n", __func__);
		return status;
	}

	mutex_init(&gLock, "radeon hd ksync");
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	radeon_vram_pool_init();
// SPDX-SnippetEnd
	r5_gpu_init();

	// find devices

	int32 found = 0;

	for (int32 cookie = 0; found < MAX_CARDS;) {
		pci_info* info = (pci_info*)malloc(sizeof(pci_info));
		if (info == NULL)
			break;

		uint32 type;
		status = get_next_radeon_hd(&cookie, *info, type);
		if (status < B_OK) {
			free(info);
			break;
		}

		// create device names & allocate device info structure

		char name[64];
		sprintf(name, "graphics/radeon_hd_%02x%02x%02x",
			info->bus, info->device,
			info->function);

		gDeviceNames[found] = strdup(name);
		if (gDeviceNames[found] == NULL)
			break;

		gDeviceInfo[found] = (radeon_info*)malloc(sizeof(radeon_info));
		if (gDeviceInfo[found] == NULL) {
			free(gDeviceNames[found]);
			break;
		}

		// initialize the structure for later use

		memset(gDeviceInfo[found], 0, sizeof(radeon_info));
		gDeviceInfo[found]->init_status = B_NO_INIT;
		gDeviceInfo[found]->id = found;
		gDeviceInfo[found]->pci = info;
		gDeviceInfo[found]->pciID = kSupportedDevices[type].pciID;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		if (gDeviceInfo[found]->pciID == 0)
			gDeviceInfo[found]->pciID = info->device_id;
		gDeviceInfo[found]->shared_area = -1;
		gDeviceInfo[found]->registers_area = -1;
		gDeviceInfo[found]->framebuffer_area = -1;
		gDeviceInfo[found]->rom_area = -1;
		gDeviceInfo[found]->doorbell_area = -1;
		gDeviceInfo[found]->kernel_window_area = -1;
		gDeviceInfo[found]->carveout_area = -1;
// SPDX-SnippetEnd
		gDeviceInfo[found]->deviceName = kSupportedDevices[type].deviceName;
		gDeviceInfo[found]->chipsetID = kSupportedDevices[type].chipsetID;
		gDeviceInfo[found]->dceMajor = kSupportedDevices[type].dceMajor;
		gDeviceInfo[found]->dceMinor = kSupportedDevices[type].dceMinor;
		gDeviceInfo[found]->displayClass = kSupportedDevices[type].displayClass;
		gDeviceInfo[found]->displayMajor = kSupportedDevices[type].displayMajor;
		gDeviceInfo[found]->displayMinor = kSupportedDevices[type].displayMinor;
		gDeviceInfo[found]->displayStepping = kSupportedDevices[type].displayStepping;
		gDeviceInfo[found]->chipsetFlags = kSupportedDevices[type].chipsetFlags;
		gDeviceInfo[found]->aperturePlus = kSupportedDevices[type].aperturePlus;
		gDeviceInfo[found]->r5Level = kSupportedDevices[type].r5Level;

		ERROR("%s: GPU(%" B_PRId32 ") %s, revision = 0x%x\n", __func__, found,
			kSupportedDevices[type].deviceName, info->revision);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		if (kSupportedDevices[type].pciID == 0) {
			ERROR("%s: pci 1002:%04x claimed by IP discovery, "
				"display version unknown\n", __func__, info->device_id);
		}
// SPDX-SnippetEnd

		found++;
	}

	gDeviceNames[found] = NULL;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (found > 0) {
		/* M10: "gpu false" is the opt-out. The level is that of the first
		 * device, the one the GPU interface drives. */
		void* settings = load_driver_settings("radeon_hd");
		int optOut = settings != NULL
			&& !get_driver_boolean_parameter(settings, "gpu", true, true);
		r5_gpu_set_level(gDeviceInfo[0]->r5Level, optOut);
		int kernel = r5_gpu_switch_named(settings, "gfx9_kernel");
		int irq = r5_gpu_switch_named(settings, "gfx9_irq");
		int gart = r5_gpu_switch_named(settings, "gfx9_gart");
		/* GPU sensors design (owner's choice 4): on by default, also with
		 * "gpu false"; "gpu_sensors false" turns the node off. */
		bool sensors = settings == NULL
			|| get_driver_boolean_parameter(settings, "gpu_sensors", true,
				true);
		if (settings != NULL)
			unload_driver_settings(settings);
		int32 published = 0;
		sR5Published[published++] = gDeviceNames[0];
		/* No node unless the kernel, the interrupt and the GART are on.
		 * RADV then finds nothing, as on Linux without amdgpu. */
		const bool makerHasCard = maker_has_a_card();
		if (!makerHasCard && r5_gpu_node_on(kernel, irq, gart)) {
			sR5GpuName = strdup("gpu/radeon_hd/0");
			if (sR5GpuName != NULL)
				sR5Published[published++] = sR5GpuName;
		}
		sensors = sensors && !makerHasCard;
		r5_gpu_set_sensors(sensors ? 1 : 0);
		sR5SensorNode = sensors;
		if (sensors)
			sR5Published[published++] = kR5SensorName;
		sR5Published[published] = NULL;
	}
// SPDX-SnippetEnd

	if (found == 0) {
		r5_gpu_uninit();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		radeon_vram_pool_uninit();
// SPDX-SnippetEnd
		mutex_destroy(&gLock);
		put_module(B_PCI_MODULE_NAME);
		ERROR("%s: no supported devices found\n", __func__);
		return ENODEV;
	}

	return B_OK;
}


extern "C" void
uninit_driver(void)
{
	TRACE("%s\n", __func__);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	r5_gpu_sleep_unregister();
// SPDX-SnippetEnd
	r5_gpu_uninit();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	radeon_vram_pool_uninit();
// SPDX-SnippetEnd
	mutex_destroy(&gLock);

	// free device related structures
	char* name;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	free(sR5GpuName);
	sR5GpuName = NULL;
	sR5Published[0] = NULL;
	sR5SensorNode = false;
// SPDX-SnippetEnd
	for (int32 index = 0; (name = gDeviceNames[index]) != NULL; index++) {
		free(gDeviceInfo[index]);
		free(name);
	}

	put_module(B_PCI_MODULE_NAME);
}


extern "C" device_hooks*
find_device(const char* name)
{
	int index;

	TRACE("%s\n", __func__);

	for (index = 0; gDeviceNames[index] != NULL; index++) {
		if (!strcmp(name, gDeviceNames[index]))
			return &gDeviceHooks;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (sR5GpuName != NULL && !strcmp(name, sR5GpuName))
		return &gR5GpuHooks;
	if (sR5SensorNode && !strcmp(name, kR5SensorName))
		return &gR5GpuSensorHooks;
// SPDX-SnippetEnd

	ERROR("%s: %s wasn't found!\n", __func__, name);
	return NULL;
}

