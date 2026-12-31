/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Gives an Intel card of the newest kind (Lunar Lake, Arc B) to Intel's own core
	for those (r5_xe.h). No other driver of R5 knows these cards, so there is nobody
	to share one with. The screen stays with the driver "framebuffer", which shows
	the picture that the computer's firmware left.
*/


#include <string.h>

#include <boot_item.h>
#include <frame_buffer_console.h>
#include <KernelExport.h>
#include <PCI.h>

#include "Driver.h"
#include "r5_xe.h"


static const uint16 kVendorIntel = 0x8086;

static r5_xe_host sHost;


static void
find_picture()
{
	const frame_buffer_boot_info* info = (const frame_buffer_boot_info*)
		get_boot_item(FRAME_BUFFER_BOOT_INFO, NULL);
	if (info == NULL || info->height <= 0 || info->bytes_per_row <= 0)
		return;
	sHost.picture_start = info->physical_frame_buffer;
	sHost.picture_bytes = (uint64)info->height * info->bytes_per_row;
}


static status_t
xe_take(gpu_driver_card* _card)
{
	pci_module_info* pci;
	status_t status = get_module(B_PCI_MODULE_NAME, (module_info**)&pci);
	if (status != B_OK)
		return status;

	// The first card that is for this core: a computer with an Arc B can have an
	// older Intel chip in its processor, too.
	pci_info info;
	status = B_ENTRY_NOT_FOUND;
	for (long i = 0; pci->get_nth_pci_info(i, &info) == B_OK; i++) {
		if (info.vendor_id != kVendorIntel || info.class_base != PCI_display
			|| r5_xe_has_card(info.device_id) == 0)
			continue;
		memset(&sHost, 0, sizeof(sHost));
		sHost.bus = info.bus;
		sHost.device = info.device;
		sHost.function = info.function;
		find_picture();
		_card->vendor = info.vendor_id;
		_card->device = info.device_id;
		_card->bus = info.bus;
		_card->slot = info.device;
		_card->function = info.function;
		status = B_OK;
		break;
	}
	put_module(B_PCI_MODULE_NAME);
	return status;
}


static void
xe_give_back()
{
}


static int
xe_start(bool video, bool /*screen*/, r5_core_card** _core)
{
	if (video)
		dprintf("%s: no video on these cards yet\n", kMaker.name);
	return r5_xe_start(&sHost, _core);
}


const gpu_driver_maker kMaker = {
	"intel_xe",
	"gpu/intel_xe/0",
	"sensors/gpu/intel_xe/0",
	"xe",
	"intel_xe_video_start",
	kVendorIntel,
	&kXeCore,
	xe_take,
	xe_give_back,
	xe_start,
	r5_xe_stop,
	r5_xe_rest,
	NULL,
	NULL,
	NULL
};
