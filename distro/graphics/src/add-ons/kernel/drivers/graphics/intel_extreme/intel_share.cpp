/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	The module through which another driver takes the drawing engines of a card
	while intel_extreme keeps its screen. intel_extreme_share.h has the
	contract, docs/design/GPU-LINUX-CORE.md section 5 the reasons.
*/


#include <string.h>

// AutoLock.h asks for <lock.h> and gets the graphics one here (guard LOCK_H);
// this is the kernel's.
#include <kernel/lock.h>
#include <util/AutoLock.h>

#include "driver.h"
#include "intel_gpu.h"


#define SHARE_LOG(x...) dprintf("intel_extreme: share: " x)


static uint64
bar_size(const pci_info& pci, int bar)
{
	uint64 size = pci.u.h0.base_register_sizes[bar];
	if ((pci.u.h0.base_register_flags[bar] & PCI_address_type)
			== PCI_address_type_64) {
		size |= (uint64)pci.u.h0.base_register_sizes[bar + 1] << 32;
	}
	return size;
}


static uint64
bar_address(const pci_info& pci, int bar)
{
	uint64 address = pci.u.h0.base_registers[bar];
	if ((pci.u.h0.base_register_flags[bar] & PCI_address_type)
			== PCI_address_type_64) {
		address |= (uint64)pci.u.h0.base_registers[bar + 1] << 32;
	}
	return address;
}


/*!	The address space of the global page table: entries of 8 bytes, a page
	each. The same register as intel_gart reads, on the graphics device as in
	Linux's gen8_gmch_probe().
*/
static uint64
ggtt_size(intel_info& info)
{
	uint64 table = 0;
	switch (get_pci_config(info.pci, BDW_GRAPHICS_MEMORY_CONTROL, 2)
			& BDW_GTT_SIZE_MASK) {
		case BDW_GTT_SIZE_2MB:
			table = 2 << 20;
			break;
		case BDW_GTT_SIZE_4MB:
			table = 4 << 20;
			break;
		case BDW_GTT_SIZE_8MB:
			table = 8 << 20;
			break;
	}
	return table / sizeof(uint64) * B_PAGE_SIZE;
}


//! Asks nothing of the card itself, so a refusal leaves it as it was.
static status_t
check_card(intel_info& info)
{
	const int generation = info.device_type.Generation();
	const uint16 id = info.pci->device_id;

	// The device table has nothing past graphics version 12.0; those chips
	// have another master interrupt register.
	if (generation < 8 || generation > 12) {
		SHARE_LOG("0x%04x is generation %d, not 8 to 12\n", id, generation);
		return B_NOT_SUPPORTED;
	}
	// Cherryview writes the size of its table in other bits, which intel_gart
	// does not know either.
	if (info.device_type.InGroup(INTEL_GROUP_CHV)) {
		SHARE_LOG("0x%04x is Cherryview\n", id);
		return B_NOT_SUPPORTED;
	}
	if (ggtt_size(info) <= bar_size(*info.pci, 2)) {
		SHARE_LOG("page table of %" B_PRIu64 " MB, aperture of %" B_PRIu64
			" MB: nothing left to share\n", ggtt_size(info) >> 20,
			bar_size(*info.pci, 2) >> 20);
		return B_NOT_SUPPORTED;
	}

	if (info.gt_taken) {
		SHARE_LOG("another driver has the card\n");
		return B_BUSY;
	}
	if (info.render_gpu != NULL || (info.id == 0 && gIntelGpuNode)
		|| intel_render_wanted(info)) {
		SHARE_LOG("R5's own drawing side has the card\n");
		return B_BUSY;
	}
	if (info.open_count > 0 && info.legacy_ring) {
		SHARE_LOG("the screen is open and runs the old ring\n");
		return B_BUSY;
	}
	return B_OK;
}


static intel_info*
find_card(uint32 index)
{
	for (uint32 i = 0; gDeviceNames[i] != NULL; i++) {
		if (i == index)
			return gDeviceInfo[i];
	}
	return NULL;
}


static status_t
share_acquire(uint32 index, intel_share_info* _info)
{
	if (_info == NULL)
		return B_BAD_VALUE;
	intel_info* card = find_card(index);
	if (card == NULL)
		return B_BAD_INDEX;

	MutexLocker _(gLock);

	status_t status = check_card(*card);
	if (status == B_OK)
		status = intel_share_start(*card);
	if (status != B_OK)
		return status;

	const pci_info& pci = *card->pci;
	memset(_info, 0, sizeof(*_info));
	_info->bus = pci.bus;
	_info->device = pci.device;
	_info->function = pci.function;
	_info->revision = pci.revision;
	_info->device_id = pci.device_id;
	_info->irq = card->irq;
	_info->use_msi = card->use_msi;
	_info->registers_area = card->registers_area;
	_info->registers = card->registers;
	_info->registers_physical = bar_address(pci, 0);
	_info->registers_size = bar_size(pci, 0);
	_info->ggtt_screen_base = 0;
	_info->ggtt_screen_size = bar_size(pci, 2);
	_info->ggtt_size = ggtt_size(*card);

	SHARE_LOG("card %" B_PRIu32 " (0x%04x) acquired, %" B_PRIu64 " of %"
		B_PRIu64 " MB of the page table kept for the screen\n", index,
		pci.device_id, _info->ggtt_screen_size >> 20, _info->ggtt_size >> 20);
	return B_OK;
}


static status_t
share_set_interrupt_hook(uint32 index, intel_gt_interrupt_hook hook,
	void* cookie)
{
	intel_info* card = find_card(index);
	if (card == NULL)
		return B_BAD_INDEX;

	MutexLocker _(gLock);
	if (!card->gt_taken)
		return B_NOT_ALLOWED;
	return intel_set_gt_hook(*card, hook, cookie);
}


static status_t
share_interrupt_done(uint32 index)
{
	// without gLock, which a caller of set_interrupt_hook() holds while it
	// waits
	intel_info* card = find_card(index);
	return card == NULL ? B_BAD_INDEX : intel_gt_interrupt_done(*card);
}


static status_t
share_set_power_hook(uint32 index, intel_power_hook hook, void* cookie)
{
	intel_info* card = find_card(index);
	if (card == NULL)
		return B_BAD_INDEX;

	// waits for a call that still runs
	MutexLocker sleepLocker(card->sleep_lock);
	MutexLocker _(gLock);
	if (!card->gt_taken)
		return B_NOT_ALLOWED;
	if (hook != NULL && card->power_hook != NULL)
		return B_BUSY;
	card->power_hook = hook;
	card->power_cookie = cookie;
	return B_OK;
}


static status_t
share_release(uint32 index)
{
	intel_info* card = find_card(index);
	if (card == NULL)
		return B_BAD_INDEX;

	MutexLocker _(gLock);
	if (!card->gt_taken)
		return B_NOT_ALLOWED;
	intel_share_stop(*card);
	SHARE_LOG("card %" B_PRIu32 " released, interrupt held for %" B_PRId64
		" us at most\n", index, card->gt_held_longest);
	return B_OK;
}


/*!	A driver put the module away and still has a card. Giving the card back
	needs gLock and the lock of agp_gart; the kernel holds the lock of the
	modules here, and both of those are held elsewhere by threads that wait for
	it. So the hook goes, the GT is quiet, and the card stays taken. The error
	keeps this image in memory, with the handler that is still installed.
*/
static status_t
put_away()
{
	status_t status = B_OK;
	for (uint32 i = 0; gDeviceNames[i] != NULL; i++) {
		if (!gDeviceInfo[i]->gt_taken)
			continue;
		intel_share_abandon(*gDeviceInfo[i]);
		SHARE_LOG("card %" B_PRIu32 " was never released: it cannot be "
			"acquired again until a restart\n", i);
		status = B_BUSY;
	}
	if (status == B_OK)
		intel_driver_put();
	return status;
}


static int32
share_std_ops(int32 op, ...)
{
	switch (op) {
		case B_MODULE_INIT:
			return intel_driver_get();
		case B_MODULE_UNINIT:
			return put_away();
	}
	return B_BAD_VALUE;
}


static intel_share_module_info sShareModule = {
	{
		INTEL_EXTREME_SHARE_MODULE_NAME,
		0,
		share_std_ops
	},
	share_acquire,
	share_set_interrupt_hook,
	share_interrupt_done,
	share_release,
	share_set_power_hook
};


module_info* modules[] = {
	(module_info*)&sShareModule,
	NULL
};
