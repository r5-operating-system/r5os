/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Gives an AMD card to AMD's own core (r5_amdgpu.h), all of it. The two drivers
	cannot be on one card. radeon_hd leaves the cards alone on which this one is on
	without a setting (r5_gpu_maker.h). Any other card only comes here where radeon_hd
	is not installed.
*/


#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#include <boot_item.h>
#include <frame_buffer_console.h>
#include <KernelExport.h>
#include <PCI.h>

#include <r5_amd_pmc.h>
#include <r5_gpu_maker.h>
#include <r5_sleep.h>

#include "Driver.h"
#include "r5_amdgpu.h"
#include "Screen.h"


static const uint16 kVendorAmd = 0x1002;

// Where the kernel finds radeon_hd. It is loaded when somebody looks for a
// graphics card, so whether it is in memory now says nothing.
static const char* const kRadeonHd[] = {
	"/boot/system/add-ons/kernel/drivers/dev/graphics/radeon_hd",
	"/boot/system/non-packaged/add-ons/kernel/drivers/dev/graphics/radeon_hd"
};

static r5_amdgpu_host sHost;


static bool
radeon_hd_is_there()
{
	for (size_t i = 0; i < B_COUNT_OF(kRadeonHd); i++) {
		int file = open(kRadeonHd[i], O_RDONLY);
		if (file >= 0) {
			close(file);
			return true;
		}
	}
	return false;
}


/*!	Whether the picture of the computer's firmware is in the memory of this card. */
static bool
shows_picture(const pci_info& info)
{
	const frame_buffer_boot_info* picture = (const frame_buffer_boot_info*)
		get_boot_item(FRAME_BUFFER_BOOT_INFO, NULL);
	if (picture == NULL || picture->physical_frame_buffer == 0)
		return false;
	for (int bar = 0; bar < 6; bar++) {
		const uint8 flags = info.u.h0.base_register_flags[bar];
		if ((flags & PCI_address_space) != 0)
			continue;
		uint64 start = info.u.h0.base_registers[bar] & PCI_address_memory_32_mask;
		uint64 size = info.u.h0.base_register_sizes[bar];
		if ((flags & PCI_address_type) == PCI_address_type_64 && bar < 5) {
			bar++;
			start |= (uint64)info.u.h0.base_registers[bar] << 32;
			size |= (uint64)info.u.h0.base_register_sizes[bar] << 32;
		}
		if (picture->physical_frame_buffer >= start
			&& picture->physical_frame_buffer - start < size) {
			return true;
		}
	}
	return false;
}


/*!	One card: there is one render node. In a computer with two it is the one that the
	firmware shows its picture on, because the screen is there. A laptop often has the
	other one first on the bus, without a screen.
*/
static status_t
find_card(pci_module_info* pci, bool isDefault, pci_info& _info)
{
	status_t status = B_ENTRY_NOT_FOUND;
	pci_info info;
	for (long i = 0; pci->get_nth_pci_info(i, &info) == B_OK; i++) {
		if (info.vendor_id != kVendorAmd || info.class_base != PCI_display
			|| (isDefault && !r5_gpu_maker_takes(info.vendor_id, info.device_id,
				info.class_base, info.class_sub))) {
			continue;
		}
		const bool shows = shows_picture(info);
		if (status != B_OK || shows)
			_info = info;
		status = B_OK;
		if (shows)
			break;
	}
	return status;
}


static status_t
amd_take(gpu_driver_card* _card)
{
	pci_module_info* pci;
	status_t status = get_module(B_PCI_MODULE_NAME, (module_info**)&pci);
	if (status != B_OK)
		return status;

	pci_info info;
	status = find_card(pci, true, info);
	if (status != B_OK) {
		if (radeon_hd_is_there()) {
			dprintf("%s: on this card AMD's own core needs a system without the"
				" driver radeon_hd; the card is left alone\n", kMaker.name);
			status = B_BUSY;
		} else
			status = find_card(pci, false, info);
	}
	put_module(B_PCI_MODULE_NAME);
	if (status != B_OK)
		return status;

	memset(&sHost, 0, sizeof(sHost));
	sHost.bus = info.bus;
	sHost.device = info.device;
	sHost.function = info.function;
	_card->vendor = info.vendor_id;
	_card->device = info.device_id;
	_card->bus = info.bus;
	_card->slot = info.device;
	_card->function = info.function;
	return B_OK;
}


static void
amd_give_back()
{
}


static int
amd_start(bool video, bool screen, r5_core_card** _core)
{
	sHost.screen = screen;
	sHost.video = video;
	return r5_amdgpu_start(&sHost, _core);
}


static int
amd_sleep(r5_core_card* core, bool idle)
{
	return r5_amdgpu_suspend(core, idle ? 1 : 0);
}


/*!	In S0ix amdgpu counts on the power controller of the processor. The kernel only
	knows some of those, and on another processor Linux leaves the card on as well.
*/
static const char*
amd_stays_awake(r5_core_card* core)
{
	const bool idle = r5_sleep_uses_s0ix();
	const char* why = r5_amdgpu_stays_awake(core, idle ? 1 : 0);
	if (why != NULL || !idle || !r5_amdgpu_is_in_processor(core))
		return why;

	pci_module_info* pci;
	if (get_module(B_PCI_MODULE_NAME, (module_info**)&pci) != B_OK)
		return " from S0ix";
	const uint16 vendor = pci->read_pci_config(0, 0, 0, PCI_vendor_id, 2);
	const uint16 device = pci->read_pci_config(0, 0, 0, PCI_device_id, 2);
	put_module(B_PCI_MODULE_NAME);
	return r5_find_pmc(vendor, device) != NULL ? NULL
		: " from S0ix: the power controller of this processor is not known";
}


const gpu_driver_maker kMaker = {
	"radeon_hd",
	"gpu/radeon_hd/0",
	"sensors/gpu/radeon_hd/0",
	"amdgpu",
	"radeon_hd",
	0x1002,
	true,
	&kAmdgpuCore,
	amd_take,
	amd_give_back,
	amd_start,
	r5_amdgpu_stop,
	r5_amdgpu_rest,
	&kScreen,
	"graphics/amd_gpu",
	r5_amdgpu_screen_device,
	NULL,
	amd_sleep,
	r5_amdgpu_resume,
	amd_stays_awake
};
