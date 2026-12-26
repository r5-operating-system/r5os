/*
 * Copyright 2026, Haiku, Inc. All rights reserved.
 * Copyright 2026 R5 Operating System Contributors
 * Distributed under the terms of the MIT License.
 *
 * SPDX-License-Identifier: MIT
 */


/*!	Suspend to idle (S0ix, "Modern Standby") for AMD64 (docs/POWER.md, section
	6). The computer stays on: no memory, processor or interrupt controller
	loses its state. It sleeps because nothing runs. The devices sleep already;
	every processor rests in its deepest idle state without a timer, and the
	firmware is told so.

	The base is arch_s2idle.cpp of air/OS (airos-works/haiku, jmgasper): the
	calls of the LPS0 device, the interrupt of ACPI as the way out, and the
	question whether a wake is real. R5's changes: the processors rest in
	their own idle threads (cpu_idle()), so none is taken from the scheduler
	and an interrupt between the last look and the halt is not lost; the
	drivers report what woke the computer (r5_sleep_note_wake()); the clock
	also comes through its own interrupt; the parts that belong to one vendor are
	in r5_s0ix_vendor.cpp.

	Everything runs in the kernel thread "r5 sleep", with interrupts on and
	without a lock. While it waits for an event no timer runs, so no kernel
	thread that waits for a time goes on either. After an event the timers run
	for a moment: the threads of ACPI find out what it was.

	system_time() goes on during S0ix, unlike in S3: the TSC runs, and to put
	it back on every processor would make times go backwards that the scheduler
	took a moment before.
*/


#include <r5_sleep.h>
#include <r5_sleep_idle.h>

#include <stdlib.h>
#include <string.h>

#include <ACPI.h>
#include <KernelExport.h>

#include <cpu.h>
#include <interrupts.h>
#include <real_time_clock.h>
#include <smp.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <util/AutoLock.h>
#include <arch/real_time_clock.h>
// SPDX-SnippetEnd
#include <arch/timer.h>
#include <arch/x86/arch_cpu.h>

#include <r5_power_profile.h>

#include "r5_rtc_alarm.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "r5_s0ix_vendor.h"
// SPDX-SnippetEnd


#define INFO(x...) dprintf("sleep: " x)


const char* r5_timer_name(void);


// The threads of ACPI get this long to find out what an event was, and to run
// the firmware's methods for it, which can wait for a time. Each further
// interrupt of ACPI starts it again.
static const bigtime_t kSettleLimit = 1000000;
static const bigtime_t kSettleInterval = 10000;

static const int32 kClockInterrupt = 8;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// How the firmware compares them: the first three fields are little endian
static const uint8 kLPS0UUIDs[R5_LPS0_INTERFACE_COUNT][16] = {
	// Intel: c4eb40a0-6cd2-11e2-bcfd-0800200c9a66
	{ 0xa0, 0x40, 0xeb, 0xc4, 0xd2, 0x6c, 0xe2, 0x11,
		0xbc, 0xfd, 0x08, 0x00, 0x20, 0x0c, 0x9a, 0x66 },
	// AMD: e3f32452-febc-43ce-9039-932122d37721
	{ 0x52, 0x24, 0xf3, 0xe3, 0xbc, 0xfe, 0xce, 0x43,
		0x90, 0x39, 0x93, 0x21, 0x22, 0xd3, 0x77, 0x21 },
	// Microsoft: 11e00d56-ce64-47ce-837b-1f898f9aa461
	{ 0x56, 0x0d, 0xe0, 0x11, 0x64, 0xce, 0xce, 0x47,
		0x83, 0x7b, 0x1f, 0x89, 0x8f, 0x9a, 0xa4, 0x61 }
};
static const uint8 kLPS0Revisions[R5_LPS0_INTERFACE_COUNT] = { 1, 0, 0 };
static const char* const kLPS0Names[R5_LPS0_INTERFACE_COUNT]
	= { "Intel", "AMD", "Microsoft" };
// SPDX-SnippetEnd


int32 gSleepIdle;

static sem_id sEventSem = -1;
static int32 sListening;
	// between the first and the last rest: the drivers' reports count
static int32 sEventPending;
	// the semaphore is released once until the thread has seen it
static int32 sReported;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static bool sHasAlarm;
static spinlock sClockLock = B_SPINLOCK_INITIALIZER;
	// for the registers of the clock, which are read in two steps
// SPDX-SnippetEnd


//	#pragma mark - events


/*!	Lets the thread look at what happened. Can be called by an interrupt
	handler.
*/
static void
note_event()
{
	if (atomic_test_and_set(&sEventPending, 1, 0) == 0)
		release_sem_etc(sEventSem, 1, B_DO_NOT_RESCHEDULE);
}


void
arch_sleep_note_wake(uint32 source)
{
	if (atomic_get(&sListening) == 0)
		return;
	atomic_or(&sReported, source);
	note_event();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
bool
arch_sleep_is_idle(void)
{
	return atomic_get(&sListening) != 0;
}
// SPDX-SnippetEnd


/*!	The interrupt of ACPI, before ACPI's own handler. It is not known yet what
	it is about.
*/
static int32
acpi_interrupt(void* /*data*/)
{
	if (atomic_get(&sListening) != 0)
		note_event();
	return B_UNHANDLED_INTERRUPT;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Reports the alarm when its time was reached. The clock says so once. */
static bool
check_clock()
{
	InterruptsSpinLocker _(sClockLock);
	if (!r5_acknowledge_rtc_alarm())
		return false;
	arch_sleep_note_wake(R5_WAKE_CLOCK);
	return true;
}


/*!	The clock has an interrupt of its own while the computer is on. Whether its
	alarm also comes through ACPI, or through the vendor's part, is up to the
	chipset.
*/
static int32
clock_interrupt(void* /*data*/)
{
	return check_clock() ? B_HANDLED_INTERRUPT : B_UNHANDLED_INTERRUPT;
}
// SPDX-SnippetEnd


//	#pragma mark - the processors


/*!	Called by cpu_idle() before a processor halts. The check and the timer go
	together: start_timers() interrupts every processor after it has cleared
	gSleepIdle.
*/
void
arch_sleep_stop_timer(void)
{
	cpu_status state = disable_interrupts();
	if (atomic_get(&gSleepIdle) != 0)
		arch_timer_clear_hardware_timer();
	restore_interrupts(state);
}


static void
leave_idle_state(void* /*cookie*/, int /*cpu*/)
{
	// The interrupt does it: the processor goes through cpu_idle() again.
}


static void
start_timer(void* /*cookie*/, int /*cpu*/)
{
	// What is due runs at this interrupt, which then sets the next one.
	arch_timer_set_hardware_timer(1000);
}


static void
stop_timers()
{
	atomic_set(&gSleepIdle, 1);
	call_all_cpus_sync(&leave_idle_state, NULL);
}


static void
start_timers()
{
	atomic_set(&gSleepIdle, 0);
	call_all_cpus_sync(&start_timer, NULL);
}


//	#pragma mark - the firmware


struct lps0_device {
	acpi_module_info*	acpi;
	char				path[256];
	uint32				masks[R5_LPS0_INTERFACE_COUNT];

	/*!	False when there is no such device. */
	bool Find(acpi_module_info* module)
	{
		acpi = module;
		memset(masks, 0, sizeof(masks));
		if (acpi->get_device("PNP0D80", 0, path, sizeof(path)) != B_OK)
			return false;
		for (int32 i = 0; i < R5_LPS0_INTERFACE_COUNT; i++) {
			status_t status = _Evaluate(i, 0, &masks[i]);
			if (status != B_OK)
				masks[i] = 0;
		}
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		masks[R5_LPS0_AMD] = r5_lps0_amd_functions(masks[R5_LPS0_AMD]);
		// SPDX-SnippetEnd
		return true;
	}

	bool HasFunctions() const
	{
		for (int32 i = 0; i < R5_LPS0_INTERFACE_COUNT; i++) {
			if (masks[i] != 0)
				return true;
		}
		return false;
	}

	/*!	A call that fails does not stop the sleep: the firmware then saves
		less. So the log has it.
	*/
	void Call(const r5_lps0_call& call)
	{
		status_t status = _Evaluate(call.interface, call.function, NULL);
		INFO("firmware: %s (%s %u): %s\n", call.name,
			kLPS0Names[call.interface], call.function, strerror(status));
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	/*!	The devices that have to sleep, by function 1 of the vendor's set. */
	void CheckDevices(r5_sleep_depth& depth)
	{
		const int32 interface = masks[R5_LPS0_INTEL] != 0 ? R5_LPS0_INTEL
			: R5_LPS0_AMD;
		if ((masks[interface] & (1u << 1)) == 0)
			return;
		acpi_data result = { ACPI_ALLOCATE_BUFFER, NULL };
		if (_Evaluate(interface, 1, result) == B_OK) {
			r5_s0ix_check_devices(acpi,
				(const acpi_object_type*)result.pointer, depth);
		}
		free(result.pointer);
	}
	// SPDX-SnippetEnd

private:
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	/*!	The caller frees the result. */
	status_t _Evaluate(int32 interface, uint32 function, acpi_data& result)
	{
		char method[sizeof(path) + 8];
		snprintf(method, sizeof(method), "%s._DSM", path);

		acpi_object_type arguments[4];
		memset(arguments, 0, sizeof(arguments));
		arguments[0].object_type = ACPI_TYPE_BUFFER;
		arguments[0].buffer.length = sizeof(kLPS0UUIDs[interface]);
		arguments[0].buffer.buffer = (void*)kLPS0UUIDs[interface];
		arguments[1].object_type = ACPI_TYPE_INTEGER;
		arguments[1].integer.integer = kLPS0Revisions[interface];
		arguments[2].object_type = ACPI_TYPE_INTEGER;
		arguments[2].integer.integer = function;
		arguments[3].object_type = ACPI_TYPE_PACKAGE;
			// an empty one
		acpi_objects list = { 4, arguments };
		return acpi->evaluate_method(NULL, method, &list, &result);
	}

	status_t _Evaluate(int32 interface, uint32 function, uint32* _mask)
	{
		acpi_data result = { ACPI_ALLOCATE_BUFFER, NULL };
		status_t status = _Evaluate(interface, function, result);
		if (status == B_OK && _mask != NULL) {
			acpi_object_type* object = (acpi_object_type*)result.pointer;
			if (object != NULL && object->object_type == ACPI_TYPE_BUFFER) {
				*_mask = r5_lps0_functions(
					(const uint8*)object->buffer.buffer,
					object->buffer.length);
			} else
				status = B_BAD_DATA;
		}
		free(result.pointer);
		return status;
	}
	// SPDX-SnippetEnd
};


//	#pragma mark - the sleep


/*!	Rests until something happens, and lets the threads of ACPI find out what.
	Returns the reasons to wake, 0 to go back to sleep.
*/
static uint32
rest(bigtime_t* _rested)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	r5_sleep_check_devices();
		// a signal from before the computer listened
	// SPDX-SnippetEnd
	stop_timers();
	bigtime_t start = system_time();
	acquire_sem(sEventSem);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	r5_sleep_check_devices();
	// SPDX-SnippetEnd
	*_rested += system_time() - start;
	start_timers();
	atomic_set(&sEventPending, 0);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const bigtime_t end = system_time() + kSettleLimit;
	while (atomic_get(&sReported) == 0 && system_time() < end) {
		if (sHasAlarm && check_clock())
			break;
		snooze(kSettleInterval);
	}
	// SPDX-SnippetEnd
	return atomic_get(&sReported);
}


status_t
arch_sleep_idle_check(bool test, char* reason, size_t size)
{
	if (strcmp(r5_timer_name(), "APIC") != 0) {
		snprintf(reason, size, "the %s timer cannot sleep", r5_timer_name());
		return B_NOT_SUPPORTED;
	}
	if (!test && (cpu_sleep_flags() & R5_POWER_F_S0IX) == 0) {
		strlcpy(reason, "the firmware does not offer S0ix", size);
		return B_NOT_SUPPORTED;
	}

	acpi_module_info* acpi;
	if (get_module(B_ACPI_MODULE_NAME, (module_info**)&acpi) != B_OK) {
		strlcpy(reason, "there is no ACPI", size);
		return B_NOT_SUPPORTED;
	}
	lps0_device device;
	bool found = device.Find(acpi) && device.HasFunctions();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (found || test)
		r5_s0ix_vendor_init(acpi);
	// SPDX-SnippetEnd
	put_module(B_ACPI_MODULE_NAME);
	if (!found && !test) {
		strlcpy(reason, "the firmware has no functions for S0ix", size);
		return B_NOT_SUPPORTED;
	}
	return B_OK;
}


status_t
arch_sleep_idle_enter(uint32 wakeAfter)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Its reference is the kernel's: the lock of the modules can be with a
	// thread that waits for a disk, and the disks sleep.
	acpi_module_info* acpi = r5_sleep_acpi();
	if (acpi == NULL)
		return B_NOT_SUPPORTED;
	// SPDX-SnippetEnd

	lps0_device device;
	if (device.Find(acpi)) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		INFO("S0ix: %s has the functions %#" B_PRIx32 " (Intel), %#" B_PRIx32
			" (AMD) and %#" B_PRIx32 " (Microsoft)\n", device.path,
			device.masks[R5_LPS0_INTEL], device.masks[R5_LPS0_AMD],
			device.masks[R5_LPS0_MICROSOFT]);
		// SPDX-SnippetEnd
	}

	int32 acpiInterrupt = -1;
	void* table;
	if (acpi->get_table("FACP", 0, &table) == B_OK) {
		uint16 value;
		memcpy(&value, (uint8*)table + 46, sizeof(value));
			// SCI_INT
		acpiInterrupt = value;
	}

	atomic_set(&sListening, 0);
	atomic_set(&sReported, 0);
	atomic_set(&sEventPending, 0);
	sEventSem = create_sem(0, "r5 sleep event");
	status_t status = sEventSem >= 0 ? B_OK : sEventSem;

	bool hasACPIInterrupt = false;
	if (status == B_OK) {
		status = acpiInterrupt < 0 ? B_NOT_SUPPORTED
			: install_io_interrupt_handler(acpiInterrupt, &acpi_interrupt,
				NULL, 0);
		hasACPIInterrupt = status == B_OK;
		if (status != B_OK) {
			INFO("S0ix: no interrupt of ACPI, so no way to wake: %s\n",
				strerror(status));
		}
	}

	bool alarm = false;
	if (status == B_OK && wakeAfter != 0) {
		alarm = r5_prepare_rtc_alarm(acpi, wakeAfter);
		if (!alarm)
			status = B_NOT_SUPPORTED;
				// or nothing might wake it
		INFO("the clock wakes the computer after %" B_PRIu32 " s: %s\n",
			wakeAfter, strerror(status));
	}

	bool slept = false;
	if (status == B_OK) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		acpi->enable_wake_devices(ACPI_POWER_STATE_ON, true,
			r5_sleep_allowed_sources());
		// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		r5_sleep_depth depth = { NULL, -1, -1, "" };
		device.CheckDevices(depth);
		// SPDX-SnippetEnd
		r5_lps0_run(device, device.masks, kR5LPS0Enter);
		bool blocked = cpu_deep_idle_blocked();
		INFO("S0ix: %" B_PRId32 " processors rest\n", smp_get_num_cpus());

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The clock is read before its interrupt has a handler, and after that
		// handler is gone: both use its registers.
		const uint64 hardwareStart = arch_rtc_get_hw_time();
		bool hasClockInterrupt = false;
		if (alarm) {
			status_t clockStatus = install_io_interrupt_handler(
				kClockInterrupt, &clock_interrupt, NULL, 0);
			hasClockInterrupt = clockStatus == B_OK;
			if (!hasClockInterrupt) {
				INFO("S0ix: no interrupt of the clock: %s\n",
					strerror(clockStatus));
			}
			InterruptsSpinLocker _(sClockLock);
			r5_set_rtc_alarm(wakeAfter);
		}
		sHasAlarm = alarm;
		atomic_set(&sListening, 1);
		r5_s0ix_vendor_enter(alarm ? wakeAfter : 0, &note_event);
		// SPDX-SnippetEnd

		bigtime_t start = system_time();
		bigtime_t rested = 0;
		uint32 others = 0;
		uint32 reasons;
		while ((reasons = rest(&rested)) == 0)
			others++;
		bigtime_t end = system_time();
		atomic_set(&sListening, 0);
		slept = true;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (hasClockInterrupt) {
			remove_io_interrupt_handler(kClockInterrupt, &clock_interrupt,
				NULL);
		}
		// By the hardware clock: the TSC can have stood still.
		const bigtime_t passed
			= (bigtime_t)(arch_rtc_get_hw_time() - hardwareStart) * 1000000;
		const bigtime_t duration = max_c(passed, end - start);
		r5_s0ix_vendor_leave(depth);
		if (depth.deepest > duration / 2)
			depth.blockers[0] = '\0';
				// It got there all the same.
		// SPDX-SnippetEnd
		r5_lps0_run(device, device.masks, kR5LPS0Leave);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		acpi->enable_wake_devices(ACPI_POWER_STATE_ON, false, 0);
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		static char text[512];
			// not on the stack; there is one sleep at a time
		r5_format_idle_sleep(text, sizeof(text), rested, reasons, others,
			blocked, depth);
		INFO("%s\n", text);
		// SPDX-SnippetEnd
		rtc_resync_from_hardware(start, end);
	}

	if (alarm)
		r5_disarm_rtc_alarm();
	if (hasACPIInterrupt)
		remove_io_interrupt_handler(acpiInterrupt, &acpi_interrupt, NULL);
	if (sEventSem >= 0)
		delete_sem(sEventSem);
	sEventSem = -1;

	INFO("%s\n", slept ? "awake again after S0ix" : "did not sleep");
	return status;
}
