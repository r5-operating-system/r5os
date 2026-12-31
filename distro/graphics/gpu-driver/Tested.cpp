/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Whether a computer has a card of this maker that the core is on for without a
	setting. The list is in r5_gpu_maker.h.
*/


#include <PCI.h>

#include <r5_gpu_maker.h>

#include "Driver.h"


/*!	Whether there is such a card in this computer. The bus is not asked when no row
	is on.
*/
bool
gpu_driver_has_default_card()
{
	bool any = false;
	for (size_t i = 0; i < B_COUNT_OF(kR5TestedCards); i++) {
		any = any || (kR5TestedCards[i].is_default
			&& kR5TestedCards[i].vendor == kMaker.vendor);
	}
	pci_module_info* pci;
	if (!any || get_module(B_PCI_MODULE_NAME, (module_info**)&pci) != B_OK)
		return false;

	pci_info info;
	bool found = false;
	for (long i = 0; !found && pci->get_nth_pci_info(i, &info) == B_OK; i++) {
		found = info.class_base == PCI_display
			&& info.vendor_id == kMaker.vendor
			&& r5_gpu_maker_is_default(info.vendor_id, info.device_id);
	}
	put_module(B_PCI_MODULE_NAME);
	return found;
}
