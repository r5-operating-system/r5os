/*
 * Copyright 2026, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT license.
 * SPDX-License-Identifier: MIT
 */


#include "InputReadyLine.h"

#include <KernelExport.h>

#include <stdlib.h>
#include <string.h>

extern "C" {
#	include "acpi.h"
}


// Shared by i2c_hid and i2c_elan.
#define TRACE_ALWAYS(x...)	dprintf("input ready: " x)


// Intel PCH GPIO pad configuration: PADCFG0 is the first of two 32-bit
// registers per pad (see Linux pinctrl-intel.c).
#define PADCFG0_GPIORXSTATE		(1U << 1)
#define PADCFG0_GPIORXDIS		(1U << 9)
#define PADCFG0_PMODE_MASK		(0xfU << 10)

// AMD FCH GPIO: one 32-bit register per pin (see Linux pinctrl-amd.h).
#define AMD_PIN_STS				(1U << 16)
#define AMD_OUTPUT_ENABLE		(1U << 23)

#define MAX_COMMUNITIES			4


struct pad_community {
	uint16	first;
	uint16	last;
};

// Sunrise Point-LP (also used by Kaby Lake-LP). Community n uses memory
// resource n of the controller. ACPI GPIO numbers are pad numbers.
static const pad_community kSunrisePointLPCommunities[] = {
	{ 0, 47 },
	{ 48, 119 },
	{ 120, 151 },
};

// AMD controllers have a single bank of pins, numbered from 0.
static const pad_community kAMDCommunities[] = {
	{ 0, 255 },
};

enum gpio_controller_type {
	GPIO_INTEL,
	GPIO_AMD,
};

static const struct {
	const char*				hid;
	gpio_controller_type	type;
	const pad_community*	communities;
	uint32					communityCount;
	uint32					padConfigOffset;
	uint32					padConfigStride;
} kGPIOControllers[] = {
	{ "INT344B", GPIO_INTEL, kSunrisePointLPCommunities,
		B_COUNT_OF(kSunrisePointLPCommunities), 0x400, 8 },
	{ "AMD0030", GPIO_AMD, kAMDCommunities,
		B_COUNT_OF(kAMDCommunities), 0, 4 },
	{ "AMDI0030", GPIO_AMD, kAMDCommunities,
		B_COUNT_OF(kAMDCommunities), 0, 4 },
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Intel controllers whose ACPI GPIO numbers are not pad numbers: each pad
// group has its own GPIO base. Community n uses memory resource n.
struct pad_group {
	uint16	firstPad;
	uint16	lastPad;
	int32	gpioBase;		// kNoGPIOBase: not reachable through ACPI
};

struct group_community {
	uint16				firstPad;
	uint16				lastPad;
	const pad_group*	groups;
	uint32				groupCount;
};

static const int32 kNoGPIOBase = -1;

// Cannon Lake-LP
static const pad_group kCannonLakeLPGroups0[] = {
	{ 0, 24, 0 },				// A
	{ 25, 50, 32 },				// B
	{ 51, 58, 64 },				// G
	{ 59, 67, kNoGPIOBase },	// SPI
};

static const pad_group kCannonLakeLPGroups1[] = {
	{ 68, 92, 96 },				// D
	{ 93, 116, 128 },			// F
	{ 117, 140, 160 },			// H
	{ 141, 172, 192 },			// vGPIO
	{ 173, 180, 224 },			// vGPIO
};

static const pad_group kCannonLakeLPGroups2[] = {
	{ 181, 204, 256 },			// C
	{ 205, 228, 288 },			// E
	{ 229, 237, kNoGPIOBase },	// JTAG
	{ 238, 243, kNoGPIOBase },	// HVCMOS
};

static const group_community kCannonLakeLPCommunities[] = {
	{ 0, 67, kCannonLakeLPGroups0, B_COUNT_OF(kCannonLakeLPGroups0) },
	{ 68, 180, kCannonLakeLPGroups1, B_COUNT_OF(kCannonLakeLPGroups1) },
	{ 181, 243, kCannonLakeLPGroups2, B_COUNT_OF(kCannonLakeLPGroups2) },
};

static const struct {
	const char*				hid;
	const group_community*	communities;
	uint32					communityCount;
} kGroupedControllers[] = {
	{ "INT34BB", kCannonLakeLPCommunities,
		B_COUNT_OF(kCannonLakeLPCommunities) },
};

// Community registers: the revision in the upper half of the first
// register, and where the pad configuration starts. From revision 0x92 a
// pad has four configuration registers, before that two.
#define COMMUNITY_REVISION			0x000
#define COMMUNITY_REVISION_SHIFT	16
#define COMMUNITY_PADCFG_OFFSET		0x00c
#define COMMUNITY_REVISION_4DW		0x92
#define PAD_BYTES_4DW				16
#define PAD_BYTES_2DW				8
// SPDX-SnippetEnd


struct gpio_interrupt {
	bool	found;
	char	controller[128];
	uint16	pin;
	uint8	triggering;
	uint8	polarity;
};

struct controller_memory {
	uint32	count;
	uint32	base[MAX_COMMUNITIES];
	uint32	length[MAX_COMMUNITIES];
};


static acpi_status
find_gpio_interrupt(ACPI_RESOURCE* resource, void* context)
{
	gpio_interrupt* interrupt = (gpio_interrupt*)context;
	if (interrupt->found || resource->Type != ACPI_RESOURCE_TYPE_GPIO)
		return AE_OK;

	ACPI_RESOURCE_GPIO& gpio = resource->Data.Gpio;
	if (gpio.ConnectionType != ACPI_RESOURCE_GPIO_TYPE_INT
		|| gpio.PinTableLength == 0 || gpio.ResourceSource.StringPtr == NULL)
		return AE_OK;

	strlcpy(interrupt->controller, gpio.ResourceSource.StringPtr,
		sizeof(interrupt->controller));
	interrupt->pin = gpio.PinTable[0];
	interrupt->triggering = gpio.Triggering;
	interrupt->polarity = gpio.Polarity;
	interrupt->found = true;
	return AE_OK;
}


static acpi_status
find_controller_memory(ACPI_RESOURCE* resource, void* context)
{
	controller_memory* memory = (controller_memory*)context;
	if (memory->count >= MAX_COMMUNITIES)
		return AE_OK;

	if (resource->Type == ACPI_RESOURCE_TYPE_FIXED_MEMORY32) {
		memory->base[memory->count] = resource->Data.FixedMemory32.Address;
		memory->length[memory->count]
			= resource->Data.FixedMemory32.AddressLength;
	} else if (resource->Type == ACPI_RESOURCE_TYPE_MEMORY32) {
		memory->base[memory->count] = resource->Data.Memory32.Minimum;
		memory->length[memory->count] = resource->Data.Memory32.AddressLength;
	} else
		return AE_OK;
	memory->count++;
	return AE_OK;
}


InputReadyLine::InputReadyLine()
	:
	fArea(-1),
	fPadConfig(NULL),
	fStateMask(PADCFG0_GPIORXSTATE),
	fActiveLow(true)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fSavedCount = 0;
	// SPDX-SnippetEnd
}


InputReadyLine::~InputReadyLine()
{
	if (fArea >= 0)
		delete_area(fArea);
}


status_t
InputReadyLine::Init(acpi_module_info* acpi, acpi_handle device)
{
	gpio_interrupt interrupt = {};
	if (acpi->walk_resources(device, (char*)"_CRS", find_gpio_interrupt,
			&interrupt) != B_OK || !interrupt.found) {
		return B_ENTRY_NOT_FOUND;
	}

	// The line must stay asserted while a report is ready.
	if (interrupt.triggering != ACPI_LEVEL_SENSITIVE
		|| (interrupt.polarity != ACPI_ACTIVE_LOW
			&& interrupt.polarity != ACPI_ACTIVE_HIGH)) {
		TRACE_ALWAYS("%s pin %u is not level triggered\n",
			interrupt.controller, interrupt.pin);
		return B_NOT_SUPPORTED;
	}

	char* hid = NULL;
	if (acpi->get_device_info(interrupt.controller, &hid, NULL, 0, NULL,
			NULL) != B_OK || hid == NULL) {
		return B_ENTRY_NOT_FOUND;
	}

	int32 type = -1;
	for (uint32 i = 0; i < B_COUNT_OF(kGPIOControllers); i++) {
		if (strcmp(hid, kGPIOControllers[i].hid) == 0) {
			type = i;
			break;
		}
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	for (uint32 i = 0; type < 0 && i < B_COUNT_OF(kGroupedControllers); i++) {
		if (strcmp(hid, kGroupedControllers[i].hid) == 0) {
			free(hid);
			return _InitGroupedPad(acpi, interrupt.controller, interrupt.pin,
				interrupt.polarity == ACPI_ACTIVE_LOW, i);
		}
	}
	// SPDX-SnippetEnd
	if (type < 0) {
		TRACE_ALWAYS("GPIO controller %s (%s) not supported\n",
			interrupt.controller, hid);
		free(hid);
		return B_NOT_SUPPORTED;
	}
	free(hid);

	acpi_handle controller;
	if (acpi->get_handle(NULL, interrupt.controller, &controller) != B_OK)
		return B_ENTRY_NOT_FOUND;

	controller_memory memory = {};
	if (acpi->walk_resources(controller, (char*)"_CRS",
			find_controller_memory, &memory) != B_OK) {
		return B_ENTRY_NOT_FOUND;
	}

	const pad_community* communities = kGPIOControllers[type].communities;
	int32 community = -1;
	for (uint32 i = 0; i < kGPIOControllers[type].communityCount; i++) {
		if (interrupt.pin >= communities[i].first
			&& interrupt.pin <= communities[i].last) {
			community = i;
			break;
		}
	}
	if (community < 0 || (uint32)community >= memory.count)
		return B_BAD_VALUE;

	uint32 offset = kGPIOControllers[type].padConfigOffset
		+ (interrupt.pin - communities[community].first)
			* kGPIOControllers[type].padConfigStride;
	if (memory.base[community] == 0
		|| offset + sizeof(uint32) > memory.length[community]) {
		return B_BAD_VALUE;
	}

	phys_addr_t address = (phys_addr_t)memory.base[community] + offset;
	phys_addr_t pageAddress = address & ~(phys_addr_t)(B_PAGE_SIZE - 1);
	void* registers;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fArea = map_physical_memory("i2c_hid input ready", pageAddress,
		B_PAGE_SIZE, B_ANY_KERNEL_ADDRESS,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA, &registers);
	// SPDX-SnippetEnd
	if (fArea < 0)
		return fArea;

	fPadConfig = (volatile uint32*)((addr_t)registers
		+ (address - pageAddress));

	// Use the pad only if it is a GPIO with its input enabled.
	uint32 padConfig = *fPadConfig;
	bool usable;
	if (kGPIOControllers[type].type == GPIO_AMD) {
		usable = (padConfig & AMD_OUTPUT_ENABLE) == 0;
		fStateMask = AMD_PIN_STS;
	} else {
		usable = (padConfig & PADCFG0_PMODE_MASK) == 0
			&& (padConfig & PADCFG0_GPIORXDIS) == 0;
		fStateMask = PADCFG0_GPIORXSTATE;
	}
	if (!usable) {
		TRACE_ALWAYS("pad %u is not a GPIO input (0x%08" B_PRIx32 ")\n",
			interrupt.pin, padConfig);
		delete_area(fArea);
		fArea = -1;
		fPadConfig = NULL;
		return B_NOT_SUPPORTED;
	}

	fActiveLow = interrupt.polarity == ACPI_ACTIVE_LOW;
	TRACE_ALWAYS("using %s pin %u\n", interrupt.controller,
		interrupt.pin);
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//!	Maps the page that holds the register at \a address.
static area_id
map_register(phys_addr_t address, const char* name,
	volatile uint32** _register)
{
	phys_addr_t pageAddress = address & ~(phys_addr_t)(B_PAGE_SIZE - 1);
	void* page;
	area_id area = map_physical_memory(name, pageAddress, B_PAGE_SIZE,
		B_ANY_KERNEL_ADDRESS, B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA, &page);
	if (area >= 0)
		*_register = (volatile uint32*)((addr_t)page + (address - pageAddress));
	return area;
}


/*!	Finds the pad of ACPI GPIO number \a gpio on a controller whose pad
	groups have their own GPIO base, and where its configuration is: the
	community says that itself.
*/
status_t
InputReadyLine::_InitGroupedPad(acpi_module_info* acpi, const char* controller,
	uint16 gpio, bool activeLow, uint32 index)
{
	const group_community* communities
		= kGroupedControllers[index].communities;
	int32 community = -1;
	uint32 pad = 0;
	for (uint32 i = 0; community < 0
			&& i < kGroupedControllers[index].communityCount; i++) {
		for (uint32 j = 0; j < communities[i].groupCount; j++) {
			const pad_group& group = communities[i].groups[j];
			if (group.gpioBase == kNoGPIOBase || gpio < group.gpioBase
				|| gpio >= group.gpioBase
					+ (group.lastPad - group.firstPad + 1)) {
				continue;
			}
			community = i;
			pad = group.firstPad + (gpio - group.gpioBase);
			break;
		}
	}
	if (community < 0) {
		TRACE_ALWAYS("%s GPIO %u is in no pad group\n", controller, gpio);
		return B_BAD_VALUE;
	}
	uint32 padInCommunity = pad - communities[community].firstPad;

	acpi_handle handle;
	if (acpi->get_handle(NULL, controller, &handle) != B_OK)
		return B_ENTRY_NOT_FOUND;

	controller_memory memory = {};
	if (acpi->walk_resources(handle, (char*)"_CRS", find_controller_memory,
			&memory) != B_OK
		|| (uint32)community >= memory.count
		|| memory.base[community] == 0) {
		return B_ENTRY_NOT_FOUND;
	}

	volatile uint32* header;
	area_id headerArea = map_register(memory.base[community],
		"i2c_hid gpio community", &header);
	if (headerArea < 0)
		return headerArea;
	uint32 revision = header[COMMUNITY_REVISION / sizeof(uint32)]
		>> COMMUNITY_REVISION_SHIFT;
	uint32 padConfigOffset = header[COMMUNITY_PADCFG_OFFSET / sizeof(uint32)];
	delete_area(headerArea);

	uint32 padBytes = revision >= COMMUNITY_REVISION_4DW
		? PAD_BYTES_4DW : PAD_BYTES_2DW;
	uint32 offset = padConfigOffset + padInCommunity * padBytes;
	if (offset + sizeof(uint32) > memory.length[community]) {
		TRACE_ALWAYS("%s pad %" B_PRIu32 " outside its community\n",
			controller, pad);
		return B_BAD_VALUE;
	}

	fArea = map_register((phys_addr_t)memory.base[community] + offset,
		"i2c_hid input ready", &fPadConfig);
	if (fArea < 0) {
		fPadConfig = NULL;
		return fArea;
	}

	uint32 padConfig = *fPadConfig;
	if ((padConfig & PADCFG0_PMODE_MASK) != 0
		|| (padConfig & PADCFG0_GPIORXDIS) != 0) {
		TRACE_ALWAYS("pad %" B_PRIu32 " is not a GPIO input (0x%08" B_PRIx32
			")\n", pad, padConfig);
		delete_area(fArea);
		fArea = -1;
		fPadConfig = NULL;
		return B_NOT_SUPPORTED;
	}

	fStateMask = PADCFG0_GPIORXSTATE;
	fActiveLow = activeLow;
	TRACE_ALWAYS("using %s GPIO %u: community %" B_PRId32 " pad %" B_PRIu32
		" (pad %" B_PRIu32 "), revision 0x%" B_PRIx32 ", config 0x%08" B_PRIx32
		"\n", controller, gpio, community, padInCommunity, pad, revision,
		padConfig);
	return B_OK;
}
// SPDX-SnippetEnd


bool
InputReadyLine::IsAsserted() const
{
	bool high = (*fPadConfig & fStateMask) != 0;
	return high != fActiveLow;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The firmware sets the pads up at the start, and it may do that differently,
	or not at all, on the way back from S3. Both registers of an Intel pad are
	kept: what it does, and its resistor. On AMD this is not done yet.
*/
void
InputReadyLine::Suspend()
{
	fSavedCount = 0;
	if (fPadConfig == NULL || fStateMask != PADCFG0_GPIORXSTATE)
		return;
	for (uint32 i = 0; i < B_COUNT_OF(fSaved); i++)
		fSaved[i] = fPadConfig[i];
	fSavedCount = B_COUNT_OF(fSaved);
}


//!	Writes only what changed: a pad that works is left alone.
void
InputReadyLine::Resume()
{
	for (uint32 i = 0; i < fSavedCount; i++) {
		// the level of the line is not a setting
		const uint32 state = i == 0 ? PADCFG0_GPIORXSTATE : 0;
		const uint32 found = fPadConfig[i];
		if (((found ^ fSaved[i]) & ~state) == 0)
			continue;
		fPadConfig[i] = fSaved[i];
		const bool isBack = ((fPadConfig[i] ^ fSaved[i]) & ~state) == 0;
		TRACE_ALWAYS("the pad lost its settings in the sleep: 0x%08" B_PRIx32
			", not 0x%08" B_PRIx32 ", %s\n", found, fSaved[i],
			isBack ? "set again" : "and it stays so");
	}
	fSavedCount = 0;
}
// SPDX-SnippetEnd
