/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Gives an Intel card to Intel's own core (r5_i915.h), all of it, with the
	screens. intel_extreme then leaves the card alone (intel_maker_screen.h).
*/


#include <string.h>

#include <KernelExport.h>
#include <PCI.h>

#include <intel_maker_screen.h>

#include "Driver.h"
#include "r5_i915.h"
#include "Screen.h"


static const uint16 kVendorIntel = 0x8086;

static r5_i915_host sHost;


static status_t
intel_take(gpu_driver_card* _card)
{
	// once in each start of the computer
	if (intel_screen_was_begun())
		return GPU_DRIVER_NOT_ITS_TURN;
	if (!intel_maker_screen_is_wanted()) {
		if (intel_screen_start_failed(INTEL_SCREEN_MARK)) {
			dprintf("%s: start check: Intel's screen code stays off. The log of the "
				"last start with it says why\n", kMaker.marks);
		}
		return GPU_DRIVER_NOT_ITS_TURN;
	}
	// somebody turned the setting on while the computer runs
	if (intel_driver_is_loaded("intel_extreme")) {
		dprintf("%s: Intel's own driver gets the screens at the next start of "
			"the computer\n", kMaker.name);
		return B_BUSY;
	}

	pci_module_info* pci;
	status_t status = get_module(B_PCI_MODULE_NAME, (module_info**)&pci);
	if (status != B_OK)
		return status;

	// The first card: there is one render node.
	pci_info info;
	status = B_ENTRY_NOT_FOUND;
	for (long i = 0; pci->get_nth_pci_info(i, &info) == B_OK; i++) {
		if (info.vendor_id != kVendorIntel || info.class_base != PCI_display)
			continue;
		memset(&sHost, 0, sizeof(sHost));
		sHost.bus = info.bus;
		sHost.device = info.device;
		sHost.function = info.function;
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
intel_give_back()
{
}


static int
intel_start(bool video, bool screen, r5_core_card** _core)
{
	// This core cannot leave the screens alone.
	if (!screen)
		return R5_CORE_NOT_SUPPORTED;
	// This add-on is gone after a start that fails; the semaphore is not.
	sem_id begun = create_sem(0, INTEL_SCREEN_BEGUN);
	if (begun < 0)
		return R5_CORE_NO_MEMORY;
	sHost.video = video ? 1 : 0;
	int answer = r5_i915_start(&sHost, _core);
	if (answer != R5_CORE_NOT_SUPPORTED)
		return answer;
	// It has not touched the card, so intel_extreme can have it, now and in the next
	// starts: that is better than the firmware's picture. A second try has no use.
	status_t status = intel_screen_give_up(INTEL_SCREEN_MARK);
	if (status != B_OK) {
		dprintf("%s: %s cannot be written: %s\n", kMaker.marks, INTEL_SCREEN_MARK,
			strerror(status));
	}
	delete_sem(begun);
	return R5_CORE_FAILED;
}


static bool
intel_draws(r5_core_card* core)
{
	return r5_i915_draws(core) != 0;
}


/*!	In S0ix Linux leaves it to the engines to turn themselves off.
*/
static int
intel_sleep(r5_core_card* core, bool idle)
{
	return r5_i915_suspend(core, idle ? 0 : 1);
}


const gpu_driver_maker kMaker = {
	"intel_extreme",
	"gpu/intel_extreme/0",
	"sensors/gpu/intel_extreme/0",
	"i915",
	"intel_extreme_screen",
	0x8086,
	true,
	&kI915Core,
	intel_take,
	intel_give_back,
	intel_start,
	r5_i915_stop,
	r5_i915_rest,
	&kScreen,
	"graphics/intel_gpu",
	r5_i915_screen_device,
	intel_draws,
	intel_sleep,
	r5_i915_resume,
	NULL,
#ifdef R5_SCREEN_TEST
	r5_i915_measure
#endif
};
