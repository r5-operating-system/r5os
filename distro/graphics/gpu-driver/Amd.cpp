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

#include <KernelExport.h>
#include <PCI.h>

#include <r5_gpu_maker.h>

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


/*!	The first such card, as in radeon_hd: there is one render node.
*/
static status_t
find_card(pci_module_info* pci, bool isDefault, pci_info& info)
{
	for (long i = 0; pci->get_nth_pci_info(i, &info) == B_OK; i++) {
		if (info.vendor_id == kVendorAmd && info.class_base == PCI_display
			&& (!isDefault
				|| r5_gpu_maker_is_default(info.vendor_id, info.device_id))) {
			return B_OK;
		}
	}
	return B_ENTRY_NOT_FOUND;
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


const gpu_driver_maker kMaker = {
	"radeon_hd",
	"gpu/radeon_hd/0",
	"sensors/gpu/radeon_hd/0",
	"amdgpu",
	"radeon_hd",
	0x1002,
	&kAmdgpuCore,
	amd_take,
	amd_give_back,
	amd_start,
	r5_amdgpu_stop,
	r5_amdgpu_rest,
	&kScreen,
	"graphics/amd_gpu",
	r5_amdgpu_screen_device,
	NULL
};
