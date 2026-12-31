/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Whether a computer has a card of this maker that the core is on for without a
	setting. r5_gpu_maker.h says which.
*/


#include <PCI.h>

#include <r5_gpu_maker.h>

#include "Driver.h"


/*!	Whether there is such a card in this computer. */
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
	put_module(B_PCI_MODULE_NAME);
	return found;
}
