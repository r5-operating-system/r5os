/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	The cards on which a maker's core was tried, and whether it is on there without
	a setting. No row is on yet. The owner decides that for each card, after a test
	stick, and then only "isDefault" changes here.
*/


#include <PCI.h>

#include "Driver.h"


struct TestedCard {
	uint16		vendor;
	uint16		device;
	bool		isDefault;
};


static const TestedCard kTested[] = {
	// Comet Lake GT2: the desktop, 3D and films, 29 Dec 2026 (CHANGELOG.md)
	{ 0x8086, 0x9b41, false },
};


bool
gpu_driver_is_default(uint16 vendor, uint16 device)
{
	for (size_t i = 0; i < B_COUNT_OF(kTested); i++) {
		if (kTested[i].vendor == vendor && kTested[i].device == device)
			return kTested[i].isDefault;
	}
	return false;
}


/*!	Whether there is such a card in this computer. The bus is not asked when no row
	is on.
*/
bool
gpu_driver_has_default_card()
{
	bool any = false;
	for (size_t i = 0; i < B_COUNT_OF(kTested); i++)
		any = any || kTested[i].isDefault;
	pci_module_info* pci;
	if (!any || get_module(B_PCI_MODULE_NAME, (module_info**)&pci) != B_OK)
		return false;

	pci_info info;
	bool found = false;
	for (long i = 0; !found && pci->get_nth_pci_info(i, &info) == B_OK; i++) {
		found = info.class_base == PCI_display
			&& gpu_driver_is_default(info.vendor_id, info.device_id);
	}
	put_module(B_PCI_MODULE_NAME);
	return found;
}
