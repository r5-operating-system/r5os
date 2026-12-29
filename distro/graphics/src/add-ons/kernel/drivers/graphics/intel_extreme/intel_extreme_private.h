/*
 * Copyright 2006-2008, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */
#ifndef INTEL_EXTREME_PRIVATE_H
#define INTEL_EXTREME_PRIVATE_H


#include <AGP.h>
#include <KernelExport.h>
#include <PCI.h>

#include "intel_extreme.h"
#include "lock.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "intel_extreme_share.h"

#include <kernel/lock.h>


struct intel_aperture_memory {
	intel_aperture_memory*	next;
	addr_t					base;
};
// SPDX-SnippetEnd


struct intel_info {
	int32			open_count;
	status_t		init_status;
	int32			id;
	pci_info*		pci;
	addr_t			aperture_base;
	aperture_id		aperture;

	addr_t			registers;

	area_id			registers_area;
	struct intel_shared_info* shared_info;
	area_id			shared_area;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Kevin Adams (RenkuOS)
// SPDX-License-Identifier: MIT
	sem_id			vblank_sem;
		// kept here as userland can write to shared_info
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	uint32			register_blocks[REGISTER_BLOCK_COUNT];
		// the kernel's own copy: read32() and write32() add these offsets
		// to the register mapping, so they must not come from shared_info
	bool			legacy_ring;
		// false when the intel_ring setting keeps the render engine for the
		// R5 GPU backend: no legacy ring, no 2D or overlay commands
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	struct intel_gpu* render_gpu;
		// the Intel render backend (intel_fence, intel_gpu.h), or NULL
// SPDX-SnippetEnd

	struct overlay_registers* overlay_registers;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Kevin Adams (RenkuOS)
// SPDX-License-Identifier: MIT
	addr_t			ring_buffer_base;
	addr_t			cursor_memory_base;
		// aperture memory the driver allocated for itself, with the overlay
		// registers; INTEL_FREE_GRAPHICS_MEMORY must not free these
// SPDX-SnippetEnd

	bool			fake_interrupts;
	uint8			irq;
	bool			use_msi;

	const char*		device_identifier;
	DeviceType		device_type;

	enum pch_info	pch_info;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The card is shared (docs/GRAPHICS.md, "Sharing an Intel card"). The
	// screen (open_count) and another drawing driver (gt_taken) each hold
	// one count of card_users; the last one turns the card off. All of it
	// changes under gLock.
	int32			card_users;
	bool			gt_taken;
		// acquire(): the drawing engines belong to another driver
	bool			irq_installed;

	// The other driver's interrupt hook. gt_hook and gt_cookie change only
	// while gt_hook_on is 0 and gt_hook_running was seen at 0.
	intel_gt_interrupt_hook	gt_hook;
	void*			gt_cookie;
	int32			gt_hook_on;
	int32			gt_hook_running;

	spinlock		master_lock;
		// the master interrupt register, with irq_installed and all of
		// gt_held*
	bool			gt_held;
		// a call of the hook waits for interrupt_done(): the master stays off
	bigtime_t		gt_held_since;
	bigtime_t		gt_held_longest;
		// since acquire(), in microseconds
	bigtime_t		gt_held_logged;

	mutex			memory_lock;
	intel_aperture_memory*	memory;
		// what the screen side has allocated: freed when it closes, also
		// while the aperture stays for the other driver

	// Sleep (intel_sleep.cpp). The hook of the other driver changes with
	// sleep_lock and gLock, taken in that order.
	mutex			sleep_lock;
	struct intel_sleep_state*	sleep;
		// NULL: this card has no sleep hook
	intel_power_hook	power_hook;
	void*			power_cookie;
	bool			interrupts_asleep;
		// with master_lock: the master stays off
// SPDX-SnippetEnd
};


static inline uint32
find_reg(const intel_info& info, uint32 target)
{
	if (REGISTER_BLOCK(target) != REGS_FLAT) {
		panic("find_reg is only supposed to be used for unrouped registers\n");
		return target;
	}

	if (info.pch_info == INTEL_PCH_NONE)
		return target;

	#define RETURN_REG(x)	case INTEL_##x: return PCH_##x;

	switch (target) {
		RETURN_REG(INTERRUPT_ENABLED)
		RETURN_REG(INTERRUPT_IDENTITY)
		RETURN_REG(INTERRUPT_MASK)
		RETURN_REG(INTERRUPT_STATUS)
	}

	#undef RETURN_REG

	panic("find_reg didn't have any matching register\n");
	return target;
}


extern bool parse_vbt_from_bios(struct intel_shared_info* info);
extern status_t intel_free_memory(intel_info& info, addr_t offset);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
extern status_t intel_free_user_memory(intel_info& info, addr_t offset);
// SPDX-SnippetEnd
extern status_t intel_allocate_memory(intel_info& info, size_t size,
	size_t alignment, uint32 flags, addr_t* _offset,
	phys_addr_t* _physicalBase = NULL);
extern status_t intel_extreme_init(intel_info& info);
extern void intel_extreme_uninit(intel_info& info);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Every call below needs gLock.
extern bool intel_render_wanted(intel_info& info);
	// the settings switch R5's own drawing side on for this card
extern status_t intel_share_start(intel_info& info);
extern void intel_share_stop(intel_info& info);
extern status_t intel_set_gt_hook(intel_info& info,
	intel_gt_interrupt_hook hook, void* cookie);
// Except these two, which take master_lock only.
extern status_t intel_gt_interrupt_done(intel_info& info);
extern void intel_share_abandon(intel_info& info);

// intel_sleep.cpp: once for each card that was found, without gLock
extern void intel_sleep_register(intel_info& info);
extern void intel_sleep_unregister(intel_info& info);
// intel_extreme.cpp, for the sleep hook of a card of graphics version 9: the
// interrupts of the screens; and all of them, with the master
extern void intel_screen_interrupts(intel_info& info, bool on);
extern void intel_interrupts_sleep(intel_info& info);
extern void intel_interrupts_wake(intel_info& info);
// intel_display_watch.cpp: no register is read while it pauses
extern void intel_display_watch_pause(bool pause);

// driver.cpp: finds the cards for whoever comes first, init_driver() or the
// module of intel_share.cpp, and forgets them after the last put
extern status_t intel_driver_get();
extern void intel_driver_put();
// SPDX-SnippetEnd

#endif  /* INTEL_EXTREME_PRIVATE_H */
