/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Whether a computer has a card of this maker that the core is on for without a
	setting. r5_gpu_maker.h says which.
*/


#include <boot_item.h>
#include <frame_buffer_console.h>
#include <KernelExport.h>
#include <PCI.h>

#include <r5_gpu_maker.h>

#include "Driver.h"


/*!	Whether the picture of the computer's firmware is in the memory of this card. */
bool
gpu_driver_shows_picture(const pci_info& info)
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


/*!	Whether a graphics card of another maker shows the picture of the firmware. */
static bool
other_maker_has_picture(pci_module_info* pci)
{
	pci_info info;
	for (long i = 0; pci->get_nth_pci_info(i, &info) == B_OK; i++) {
		if (info.class_base == PCI_display && info.vendor_id != kMaker.vendor
			&& gpu_driver_shows_picture(info)) {
			return true;
		}
	}
	return false;
}


/*!	Whether there is such a card in this computer. A core that also runs the screens
	is not for a second card: the one that shows the firmware's picture renders, and
	from another card the processor would have to copy every picture. Without a
	picture, or with it in no card, nothing says which one that is.
*/
bool
gpu_driver_has_default_card()
{
	pci_module_info* pci;
	if (!kMaker.by_table || get_module(B_PCI_MODULE_NAME, (module_info**)&pci) != B_OK)
		return false;

	pci_info info;
	bool found = false;
	for (long i = 0; !found && pci->get_nth_pci_info(i, &info) == B_OK; i++) {
		found = info.vendor_id == kMaker.vendor
			&& r5_gpu_maker_takes(info.vendor_id, info.device_id, info.class_base,
				info.class_sub);
	}
	if (found && kMaker.screen != NULL && other_maker_has_picture(pci)) {
		dprintf("%s: the picture is on a card of another maker, so this card is not "
			"used\n", kMaker.name);
		found = false;
	}
	put_module(B_PCI_MODULE_NAME);
	return found;
}
