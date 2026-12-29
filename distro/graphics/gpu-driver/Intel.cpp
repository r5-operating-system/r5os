/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Takes the drawing engines of an Intel card from intel_extreme, which keeps
	the screen and the interrupt (intel_extreme_share.h), and gives them to
	Intel's own core (r5_i915.h).
*/


#include <string.h>

#include <KernelExport.h>

#include <intel_extreme_share.h>
#include <r5_sleep.h>

#include "Driver.h"
#include "r5_i915.h"


// The first card, as intel_extreme's own drawing side: there is one render node.
static const uint32 kIndex = 0;

static intel_share_module_info* sShare;
static r5_i915_host sHost;


/*!	In the interrupt. The thread that looks at the engines has to run soon: until
	it is done the screen has no interrupts either.
*/
static int32
interrupt_hook(void* /*cookie*/, uint32 master)
{
	r5_i915_interrupt(master);
	return B_INVOKE_SCHEDULER;
}


static void
take_interrupts(void* /*cookie*/, int on)
{
	status_t status = sShare->set_interrupt_hook(kIndex,
		on != 0 ? interrupt_hook : NULL, NULL);
	// Without interrupts every job looks as if it hangs, and the core gives up.
	if (status != B_OK) {
		dprintf("%s: no interrupt for the drawing side: %s\n", kMaker.name,
			strerror(status));
	}
}


static void
interrupts_on(void* /*cookie*/)
{
	sShare->interrupt_done(kIndex);
}


static status_t
intel_take(gpu_driver_card* _card)
{
	status_t status = get_module(INTEL_EXTREME_SHARE_MODULE_NAME,
		(module_info**)&sShare);
	if (status != B_OK)
		return status;

	intel_share_info info;
	status = sShare->acquire(kIndex, &info);
	if (status != B_OK) {
		put_module(INTEL_EXTREME_SHARE_MODULE_NAME);
		sShare = NULL;
		return status;
	}

	memset(&sHost, 0, sizeof(sHost));
	sHost.bus = info.bus;
	sHost.device = info.device;
	sHost.function = info.function;
	sHost.screen_start = info.ggtt_screen_base;
	sHost.screen_bytes = info.ggtt_screen_size;
	sHost.take_interrupts = take_interrupts;
	sHost.interrupts_on = interrupts_on;

	_card->vendor = 0x8086;
	_card->device = info.device_id;
	return B_OK;
}


static void
intel_give_back()
{
	sShare->release(kIndex);
	put_module(INTEL_EXTREME_SHARE_MODULE_NAME);
	sShare = NULL;
}


static int
intel_start(bool video, r5_core_card** _core)
{
	sHost.video = video ? 1 : 0;
	return r5_i915_start(&sHost, _core);
}


/*!	In S0ix the card keeps its power, and then Linux leaves it to the engines to
	turn themselves off.
*/
static int
intel_sleep(r5_core_card* core)
{
	return r5_i915_suspend(core, r5_sleep_uses_s0ix() ? 0 : 1);
}


static status_t
intel_set_power_hook(status_t (*hook)(void* cookie, bool resume))
{
	return sShare->set_power_hook(kIndex, hook, NULL);
}


const gpu_driver_maker kMaker = {
	"intel_extreme",
	"gpu/intel_extreme/0",
	"sensors/gpu/intel_extreme/0",
	"i915",
	&kI915Core,
	intel_take,
	intel_give_back,
	intel_start,
	r5_i915_stop,
	NULL,
	intel_sleep,
	r5_i915_resume,
	intel_set_power_hook
};
