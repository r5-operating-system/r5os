/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_GPU_PICTURE_H
#define R5_GPU_PICTURE_H


/*!	Which graphics card shows the picture of the computer's firmware: the screen is
	there. Every driver that has to know which card is the main one asks here, so that
	all of them say the same. For drivers.
*/


#include <boot_item.h>
#include <frame_buffer_console.h>
#include <PCI.h>


/*!	Whether the picture of the computer's firmware is in the memory of this card. */
static inline bool
r5_gpu_shows_picture(const pci_info& info)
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


/*!	Whether a graphics card of another maker shows it. */
static inline bool
r5_gpu_other_maker_has_picture(pci_module_info* pci, uint16 vendor)
{
	pci_info info;
	for (long i = 0; pci->get_nth_pci_info(i, &info) == B_OK; i++) {
		if (info.class_base == PCI_display && info.vendor_id != vendor
			&& r5_gpu_shows_picture(info)) {
			return true;
		}
	}
	return false;
}


#endif	/* R5_GPU_PICTURE_H */
