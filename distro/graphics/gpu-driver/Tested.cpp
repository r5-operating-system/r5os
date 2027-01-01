/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Whether the core is on in this start: what the settings say, and without them
	whether the computer has a card of this maker that it is on for. r5_gpu_maker.h
	says which.
*/


#include <driver_settings.h>
#include <KernelExport.h>
#include <PCI.h>
#include <safemode.h>

#include <r5_gpu_maker.h>
#include <r5_gpu_picture.h>

#include "Driver.h"


/*!	The person asked for the simplest picture there is. */
bool
gpu_driver_is_safe_mode()
{
	return get_safemode_boolean(B_SAFEMODE_SAFE_MODE, false)
		|| get_safemode_boolean(B_SAFEMODE_FAIL_SAFE_VIDEO_MODE, false);
}


gpu_driver_choice
gpu_driver_read_choice()
{
	if (gpu_driver_is_safe_mode())
		return GPU_DRIVER_OFF;
	void* settings = load_driver_settings(kMaker.name);
	if (settings == NULL)
		return GPU_DRIVER_BY_CARD;
	gpu_driver_choice choice = GPU_DRIVER_BY_CARD;
	if (!get_driver_boolean_parameter(settings, "gpu", true, true))
		choice = GPU_DRIVER_OFF;
	else if (get_driver_boolean_parameter(settings, "gpu_maker_core", false, false))
		choice = GPU_DRIVER_ON;
	unload_driver_settings(settings);
	return choice;
}


/*!	Whether there is such a card in this computer. A core that also runs the screens
	is not for a second card: the one that shows the firmware's picture renders, and
	from another card the processor would have to copy every picture. Without a
	picture, or with it in no card, nothing says which one that is.
*/
static bool
has_default_card()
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
	if (found && kMaker.screen != NULL
		&& r5_gpu_other_maker_has_picture(pci, kMaker.vendor)) {
		dprintf("%s: the picture is on a card of another maker, so this card does not "
			"get the maker's screen code\n", kMaker.marks);
		found = false;
	}
	put_module(B_PCI_MODULE_NAME);
	return found;
}


bool
gpu_driver_is_wanted()
{
	gpu_driver_choice choice = gpu_driver_read_choice();
	return choice == GPU_DRIVER_ON
		|| (choice == GPU_DRIVER_BY_CARD && has_default_card());
}
