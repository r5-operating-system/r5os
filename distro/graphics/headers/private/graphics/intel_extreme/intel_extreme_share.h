/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef INTEL_EXTREME_SHARE_H
#define INTEL_EXTREME_SHARE_H


/*!	The private kernel module through which another driver takes the drawing
	engines of an Intel card while intel_extreme keeps the screen
	(docs/design/GPU-LINUX-CORE.md, step L2b). Not for applications. A change
	gets a new version in the name.

	Order: acquire(), keep out of the screen's part of the global page table,
	set_interrupt_hook(), unmask the GT interrupts, which acquire() masked. A
	driver that can sleep calls set_power_hook() last.
	Back: set_power_hook(NULL), mask the interrupts, set_interrupt_hook(NULL),
	stop the thread that calls interrupt_done(), release().

	The calls may block. Do not call them from B_MODULE_INIT or
	B_MODULE_UNINIT: those run with the module lock held, and the screen side
	takes that lock after its own.
*/


#include <OS.h>
#include <module.h>


// Where the driver's file is, so get_module() finds the running image.
#define INTEL_EXTREME_SHARE_MODULE_NAME	"drivers/bin/intel_extreme/share/v2"


/*!	Called in the interrupt handler, with the master interrupt off. None of
	intel_extreme's locks is held, but the kernel holds the lock of the
	interrupt vector: the hook must not install or remove an interrupt handler.
	\a master has only the bits of the GT: 0 to 6 of 0x44200 before
	Gen 11, 0 and 1 of 0x190010 from Gen 11 on. Returns B_HANDLED_INTERRUPT or
	B_INVOKE_SCHEDULER.
	The master stays off, for the screen too, until interrupt_done(); the hook
	is not called again before that. The other driver clears the GT's own
	interrupt registers in between, in a thread if it likes.
*/
typedef int32 (*intel_gt_interrupt_hook)(void* cookie, uint32 master);


/*!	Around sleep, in a thread of the kernel, while the programs are stopped.
	With \a resume false the screens are off already, and the interrupts of the
	GT still come: the other driver puts the drawing engines to rest and masks
	them. An error leaves the engines working, and the computer stays awake.
	With \a resume true the card has power again, everything of the GT is as
	after a start, its interrupts are masked, and the screens are still off. An
	error does not keep the screens off.
	The calls below that block may be used, except set_power_hook() and
	release().
*/
typedef status_t (*intel_power_hook)(void* cookie, bool resume);


struct intel_share_info {
	uint8		bus;
	uint8		device;
	uint8		function;
	uint8		revision;
	uint16		device_id;
	uint16		irq;
		// for a log line; intel_extreme has the only handler
	bool		use_msi;

	area_id		registers_area;
	addr_t		registers;
	phys_addr_t	registers_physical;
	uint64		registers_size;
		// the whole BAR 0, mapped uncached: the registers, then the page
		// table entries

	// Address ranges in the global page table, in bytes. The other driver
	// leaves [base, base + size) alone; the rest up to ggtt_size is its own.
	uint64		ggtt_screen_base;
	uint64		ggtt_screen_size;
	uint64		ggtt_size;
};


struct intel_share_module_info {
	module_info	info;

	/*!	B_BAD_INDEX: no such card. B_NOT_SUPPORTED: the card cannot be shared.
		B_BUSY: R5's own drawing side has it or is switched on for it, another
		driver has it, or the screen was opened first and runs the old ring.
		Any other error: the card did not start, and nothing was left on.
	*/
	status_t	(*acquire)(uint32 index, intel_share_info* _info);

	/*!	A NULL hook takes the old one away and returns when no call to it still
		runs. It ends an interrupt that still waits for interrupt_done().
		A late interrupt_done() is harmless while there is no hook. The thread
		that calls it must have stopped before another hook is set, whose
		interrupt it would end, and before release().
		B_NOT_ALLOWED without acquire(), B_BUSY when a hook is set.
	*/
	status_t	(*set_interrupt_hook)(uint32 index,
					intel_gt_interrupt_hook hook, void* cookie);

	/*!	Once after each call of the hook, from any thread or from the hook: the
		GT's interrupt registers are clear, and the master may go on again.
		Takes no lock that the calls above hold. B_NOT_ALLOWED, and nothing
		done, when no call of the hook waits for it.
	*/
	status_t	(*interrupt_done)(uint32 index);

	/*!	Takes the hook away as above, masks the GT interrupts, and gives the
		card back. The screen stays when it is open. No interrupt_done() may
		run or follow.
		A module that is put away without this keeps the card until a restart.
	*/
	status_t	(*release)(uint32 index);

	/*!	Without a hook the computer does not go to sleep while the card is
		acquired. A NULL hook takes the old one away and returns when no call to
		it still runs; release() does not wait for one.
		B_NOT_ALLOWED without acquire(), B_BUSY when a hook is set.
	*/
	status_t	(*set_power_hook)(uint32 index, intel_power_hook hook,
					void* cookie);
};


#endif	/* INTEL_EXTREME_SHARE_H */
