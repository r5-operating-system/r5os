/*
 * Copyright 2026, Haiku, Inc. All rights reserved.
 * Copyright 2026 R5 Operating System Contributors
 * Distributed under the terms of the MIT License.
 *
 * SPDX-License-Identifier: MIT
 */


/*!	ACPI S3 (suspend to RAM) for AMD64 (docs/POWER.md, section 6).

	The base is arch_suspend.cpp of air/OS (airos-works/haiku, jmgasper): the
	saved context, the trampoline, the restart of the other processors and
	the RTC alarm (from arch_s2idle.cpp). R5's changes: the low memory comes
	from the boot loader, a processor that does not park gets its request
	taken back, no wait is without an end, and the MTRRs, the microcode, the
	errata settings and the speed control registers are restored, too.

	What is held when: r5_sleep.cpp calls arch_sleep_enter() from the kernel
	thread "r5 sleep", after the user threads and the devices stopped. It
	holds no lock of the kernel. Until "park" interrupts are on. From there
	until the other processors run again they are off on this processor, and
	the others halt with interrupts off, so nothing in between may wait for
	another processor or take a lock that one of them could hold. They hold
	none: they were taken from the scheduler before, and they stop in their
	idle loop (cpu_idle()), not in the interrupt that asks for it. An
	interrupt could come while one spins for a lock with another one held
	(acquire_spinlock() handles messages while it waits).
*/


#include <r5_sleep.h>
#include <r5_sleep_order.h>

#include <stdio.h>
#include <string.h>

#include <ACPI.h>
#include <KernelExport.h>

#include <boot/kernel_args.h>
#include <cpu.h>
#include <debug.h>
#include <kernel.h>
#include <real_time_clock.h>
#include <scheduler.h>
#include <smp.h>
#include <thread.h>
#include <timer.h>
#include <arch/smp.h>
#include <arch/timer.h>
#include <arch/x86/apic.h>
#include <arch/x86/arch_cpu.h>
#include <arch/x86/arch_kernel.h>
#include <arch/x86/arch_smp.h>
#include <arch/x86/arch_system_info.h>
#include <arch/x86/descriptors.h>
#include <arch/x86/ioapic.h>
#include <arch/x86/r5_msr.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include <driver_settings.h>
#include <drivers/smbios.h>

#include <boot/r5_acpi_nvs.h>
#include <boot_item.h>
#include <lock.h>
#include <r5_power_profile.h>
#include <r5_sleep_idle.h>
#include <util/AutoLock.h>

#include "acpi_irq_routing_table.h"
#include "r5_rtc_alarm.h"
// SPDX-SnippetEnd


#define INFO(x...) dprintf("sleep: " x)


extern bool gHasXsave;
extern uint64 gXsaveMask;

const char* r5_timer_name(void);
	// arch_timer.cpp


// The registers that a processor loses in S3 and that no other code here
// sets again. Read when the computer goes to sleep, and written back only
// where the value changed. A register the processor does not have is skipped.
static const uint32 kKeptRegisters[] = {
	IA32_MSR_ENERGY_PERF_BIAS,
	IA32_MSR_PM_ENABLE,
		// before the HWP registers: those fault while it is off
	IA32_MSR_HWP_INTERRUPT,
	IA32_MSR_HWP_REQUEST_PKG,
	IA32_MSR_HWP_REQUEST,
	IA32_MSR_PERF_CTL,
	MSR_AMD_CPPC_ENABLE,
	MSR_AMD_CPPC_REQ
};
static const size_t kKeptRegisterCount = B_COUNT_OF(kKeptRegisters);

static const uint32 kFixedMTRRs[] = {
	0x250, 0x258, 0x259,
	0x268, 0x269, 0x26a, 0x26b, 0x26c, 0x26d, 0x26e, 0x26f
};
	// Intel SDM vol. 3, "Fixed Range MTRRs"
static const uint32 kMaxVariableMTRRs = 16;
static const uint64 kMTRREnable = 1 << 11;
static const uint64 kMTRRFixedSupported = 1 << 8;


struct x86_suspend_context {
	// saved and restored by r5_suspend_asm.S
	uint64	rbx;
	uint64	rbp;
	uint64	r12;
	uint64	r13;
	uint64	r14;
	uint64	r15;
	uint64	rsp;
	uint64	rip;
	uint64	rflags;
	uint64	cr0;
	uint64	cr3;
	uint64	cr4;
	uint64	efer;
	uint64	gs_base;
	uint64	kernel_gs_base;
	uint64	fs_base;
	uint8	gdtr[10];

	// handled in C
	uint64	star;
	uint64	lstar;
	uint64	cstar;
	uint64	fmask;
	uint64	sysenter_cs;
	uint64	sysenter_esp;
	uint64	sysenter_eip;
	uint64	pat;
	uint64	tsc_aux;
	uint64	tsc;
	int16	acpi_processor_id;

	uint64	kept[kKeptRegisterCount];
	bool	kept_valid[kKeptRegisterCount];

	uint64	mtrr_default;
	uint64	mtrr_fixed[B_COUNT_OF(kFixedMTRRs)];
	uint64	mtrr_base[kMaxVariableMTRRs];
	uint64	mtrr_mask[kMaxVariableMTRRs];
};


struct x86_wakeup_args {
	uint32	trampoline;
	uint32	gdtr32;
	uint32	pml4;
	uint32	padding;
	uint64	entry;
	uint64	context;
	uint64	stack;

	// temporary GDT
	uint16	gdt_limit;
	uint32	gdt_base;
	uint16	padding2;
	uint64	gdt[4];
} _PACKED;


extern "C" void x86_wakeup_trampoline(void);
extern "C" void x86_wakeup_trampoline_args(void);
extern "C" void x86_wakeup_trampoline_end(void);
extern "C" int x86_suspend_save_context(x86_suspend_context* context)
	__attribute__((returns_twice));
	// 0 when it saved the context, 1 when the processor comes back
extern "C" void x86_resume_entry(void);
extern "C" void x86_suspend_restore_cpu(x86_suspend_context* context);


// The pages below 640 KB the boot loader set aside: the arguments (with the
// stack and the progress byte), the code, and three page tables.
enum {
	kArgsPage = 0,
	kCodePage,
	kPML4Page,
	kPDPTPage,
	kPageDirectoryPage
};
	// the trampoline stores its progress at this offset of the argument page
static const size_t kProgressOffset = 0xff0;

static const uint64 kPagePresent = 1 << 0;
static const uint64 kPageWritable = 1 << 1;
static const uint64 kPageLarge = 1 << 7;
static const uint64 kPageAddressMask = 0x000ffffffffff000ULL;

static const bigtime_t kParkLimit = 1000000;
	// a processor answers within a second, or the computer stays awake
static const bigtime_t kRestartLimit = 1000000;
	// for a processor to come through the trampoline, for each try
static const int32 kRestartTries = 3;
static const bigtime_t kRestoreLimit = 10000000;
	// and then to have its registers and its microcode back, after another one
	// that is slow with it
static const bigtime_t kDeliveryLimit = 100000;
static const bigtime_t kAskInterval = 1000;
static const uint32 kMinWakeAfter = 2;
	// The clock counts whole seconds, and an alarm that comes before the
	// computer sleeps does not wake it.

int32 gSleepParkRequest;

static phys_addr_t sLowPages;
static x86_suspend_context sContexts[SMP_MAX_CPUS];
static int32 sParkState[SMP_MAX_CPUS];
static bool sSlept;
	// while the processors come back from S3, not from a cancelled sleep
static uint64 sTSCDelta;
static bool sHasTSCAdjust;
static bool sHasTSCAux;
static bool sHasPAT;
static bool sHasMTRR;
static uint32 sVariableMTRRs;
static bool sHasFixedMTRRs;

static acpi_module_info* sACPI;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static uint32 sWakeSources;
	// what the firmware can let wake the computer from S3
static const uint64 kNVSLimit = 0x100000000ULL;
	// The boot loaders map all below it, whatever the memory is.
static mutex sNVSLock = MUTEX_INITIALIZER("r5 sleep nvs");
static const r5_acpi_nvs_args* sNVS;
static uint8* sNVSCopy;
	// NULL when the firmware keeps this memory itself
// SPDX-SnippetEnd


static inline phys_addr_t
low_page(int32 index)
{
	return sLowPages + (phys_addr_t)index * B_PAGE_SIZE;
}


static inline void*
low_page_address(int32 index)
{
	return (void*)(KERNEL_PMAP_BASE + low_page(index));
}


static inline volatile uint8*
progress()
{
	return (volatile uint8*)low_page_address(kArgsPage) + kProgressOffset;
}


//	#pragma mark - RTC alarm


static const uint8 kRTCSecond = 0x00;
static const uint8 kRTCAlarmSecond = 0x01;
static const uint8 kRTCMinute = 0x02;
static const uint8 kRTCAlarmMinute = 0x03;
static const uint8 kRTCHour = 0x04;
static const uint8 kRTCAlarmHour = 0x05;
static const uint8 kRTCDay = 0x07;
static const uint8 kRTCMonth = 0x08;
static const uint8 kRTCYear = 0x09;
static const uint8 kRTCStatusA = 0x0a;
static const uint8 kRTCStatusB = 0x0b;
static const uint8 kRTCStatusC = 0x0c;
static const uint8 kRTCUpdating = 0x80;
static const uint8 kRTCAlarmEnable = 0x20;
static const uint8 kRTCBinary = 0x04;
static const uint8 kRTC24Hours = 0x02;

static const uint32 kSecondsPerDay = 24 * 60 * 60;

static uint8 sRTCDayAlarm;


static uint8
rtc_read(uint8 index)
{
	out8(index, 0x70);
	return in8(0x71);
}


static void
rtc_write(uint8 index, uint8 value)
{
	out8(index, 0x70);
	out8(value, 0x71);
}


static uint32
rtc_alarm_event(void* /*data*/)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	r5_sleep_note_wake(R5_WAKE_CLOCK);
	// SPDX-SnippetEnd
	return 1;
		// ACPI_INTERRUPT_HANDLED
}


static uint32
rtc_decode(uint8 value, uint8 statusB)
{
	return (statusB & kRTCBinary) != 0
		? value : (value >> 4) * 10 + (value & 0x0f);
}


static uint8
rtc_encode(uint32 value, uint8 statusB)
{
	return (statusB & kRTCBinary) != 0
		? value : ((value / 10) << 4) | (value % 10);
}


static uint32
rtc_seconds_of_day(uint8 statusB)
{
	// Don't mix the seconds before a rollover with the new minutes.
	uint8 hourValue = 0, minute = 0, second = 0;
	for (int32 attempt = 0; attempt < 3; attempt++) {
		for (int32 i = 0; i < 10000
				&& (rtc_read(kRTCStatusA) & kRTCUpdating) != 0; i++) {
			spin(1);
		}
		second = rtc_read(kRTCSecond);
		minute = rtc_read(kRTCMinute);
		hourValue = rtc_read(kRTCHour);
		if (rtc_read(kRTCSecond) == second
			&& (rtc_read(kRTCStatusA) & kRTCUpdating) == 0) {
			break;
		}
	}
	uint32 hour = rtc_decode(hourValue & 0x7f, statusB);
	if ((statusB & kRTC24Hours) == 0)
		hour = hour % 12 + ((hourValue & 0x80) != 0 ? 12 : 0);
	return (hour * 60 + rtc_decode(minute, statusB)) * 60
		+ rtc_decode(second, statusB);
}


/*!	Prepares for an alarm of the clock after \a seconds, less than a day.
	set_rtc_alarm() sets it.
*/
static bool
prepare_rtc_alarm(uint32 seconds)
{
	if (seconds == 0 || seconds >= kSecondsPerDay)
		return false;
	if (sACPI->install_fixed_event_handler(ACPI_EVENT_RTC, &rtc_alarm_event,
			NULL) != B_OK) {
		return false;
	}

	// FADT DAY_ALRM (byte 106), the CMOS index of the day of month alarm; 0
	// for none
	sRTCDayAlarm = 0;
	void* table;
	if (sACPI->get_table("FACP", 0, &table) == B_OK)
		sRTCDayAlarm = *((uint8*)table + 106);

	cpu_status state = disable_interrupts();
	rtc_write(kRTCStatusB, rtc_read(kRTCStatusB) & ~kRTCAlarmEnable);
	rtc_read(kRTCStatusC);
		// clears a pending alarm flag
	restore_interrupts(state);
	sACPI->reset_fixed_event(ACPI_EVENT_RTC);
	sACPI->enable_fixed_event(ACPI_EVENT_RTC);
	return true;
}


/*!	Lets the clock wake the computer \a seconds from now. Called with
	interrupts off, as the last thing before the computer sleeps, so that the
	alarm cannot come before.
*/
static void
set_rtc_alarm(uint32 seconds)
{
	seconds = max_c(seconds, kMinWakeAfter);

	uint8 statusB = rtc_read(kRTCStatusB);
	uint32 time = rtc_seconds_of_day(statusB) + seconds;
	uint32 day = rtc_decode(rtc_read(kRTCDay), statusB);
	uint32 month = rtc_decode(rtc_read(kRTCMonth), statusB);
	uint32 year = rtc_decode(rtc_read(kRTCYear), statusB);

	if (time >= kSecondsPerDay) {
		time -= kSecondsPerDay;
		static const uint8 kDays[] = {
			31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
		uint32 days = month >= 1 && month <= 12 ? kDays[month - 1] : 31;
		if (month == 2 && year % 4 == 0)
			days = 29;
		day = day >= days ? 1 : day + 1;
	}

	uint32 hour = time / 3600;
	uint8 hourValue;
	if ((statusB & kRTC24Hours) == 0) {
		hourValue = rtc_encode(hour % 12 == 0 ? 12 : hour % 12, statusB)
			| (hour >= 12 ? 0x80 : 0);
	} else
		hourValue = rtc_encode(hour, statusB);

	rtc_write(kRTCAlarmSecond, rtc_encode(time % 60, statusB));
	rtc_write(kRTCAlarmMinute, rtc_encode(time / 60 % 60, statusB));
	rtc_write(kRTCAlarmHour, hourValue);
	if (sRTCDayAlarm != 0)
		rtc_write(sRTCDayAlarm, rtc_encode(day, statusB));
	rtc_read(kRTCStatusC);
	sACPI->reset_fixed_event(ACPI_EVENT_RTC);
	rtc_write(kRTCStatusB, statusB | kRTCAlarmEnable);
}


static void
disarm_rtc_alarm()
{
	sACPI->disable_fixed_event(ACPI_EVENT_RTC);
	cpu_status state = disable_interrupts();
	rtc_write(kRTCStatusB, rtc_read(kRTCStatusB) & ~kRTCAlarmEnable);
	rtc_read(kRTCStatusC);
	restore_interrupts(state);
	sACPI->reset_fixed_event(ACPI_EVENT_RTC);
	sACPI->remove_fixed_event_handler(ACPI_EVENT_RTC, &rtc_alarm_event);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The same for S0ix (r5_s2idle.cpp). There is one sleep at a time, so sACPI
	is free then.
*/
bool
r5_prepare_rtc_alarm(acpi_module_info* acpi, uint32 seconds)
{
	sACPI = acpi;
	return prepare_rtc_alarm(seconds);
}


/*!	With interrupts off, like set_rtc_alarm(). */
void
r5_set_rtc_alarm(uint32 seconds)
{
	set_rtc_alarm(seconds);
}


void
r5_disarm_rtc_alarm()
{
	disarm_rtc_alarm();
}


/*!	In the interrupt of the clock: whether its alarm was the reason. */
bool
r5_acknowledge_rtc_alarm()
{
	return (rtc_read(kRTCStatusC) & kRTCAlarmEnable) != 0;
		// the flag is the same bit as the switch
}
// SPDX-SnippetEnd


//	#pragma mark - registers


static void
halt_for_good()
{
	while (true)
		asm volatile("cli; hlt");
}


static void
save_mtrrs(x86_suspend_context* context)
{
	if (!sHasMTRR)
		return;

	context->mtrr_default = x86_read_msr(IA32_MSR_MTRR_DEFAULT_TYPE);
	if (sHasFixedMTRRs) {
		for (size_t i = 0; i < B_COUNT_OF(kFixedMTRRs); i++)
			context->mtrr_fixed[i] = x86_read_msr(kFixedMTRRs[i]);
	}
	for (uint32 i = 0; i < sVariableMTRRs; i++) {
		context->mtrr_base[i]
			= x86_read_msr(IA32_MSR_MTRR_PHYSICAL_BASE_0 + 2 * i);
		context->mtrr_mask[i]
			= x86_read_msr(IA32_MSR_MTRR_PHYSICAL_MASK_0 + 2 * i);
	}
}


static bool
mtrrs_differ(const x86_suspend_context* context)
{
	if (x86_read_msr(IA32_MSR_MTRR_DEFAULT_TYPE) != context->mtrr_default)
		return true;
	if (sHasFixedMTRRs) {
		for (size_t i = 0; i < B_COUNT_OF(kFixedMTRRs); i++) {
			if (x86_read_msr(kFixedMTRRs[i]) != context->mtrr_fixed[i])
				return true;
		}
	}
	for (uint32 i = 0; i < sVariableMTRRs; i++) {
		if (x86_read_msr(IA32_MSR_MTRR_PHYSICAL_BASE_0 + 2 * i)
				!= context->mtrr_base[i]
			|| x86_read_msr(IA32_MSR_MTRR_PHYSICAL_MASK_0 + 2 * i)
				!= context->mtrr_mask[i]) {
			return true;
		}
	}
	return false;
}


/*!	Writes the memory types back, the MTRRs only where the firmware set other
	ones: the sequence of Intel SDM vol. 3, "MTRR Considerations in MP
	Systems", without its rendezvous. The others are still halted, or wait
	for this processor.
*/
static void
restore_memory_types(const x86_suspend_context* context)
{
	uint64 cr0 = x86_read_cr0();
	x86_write_cr0((cr0 | CR0_CACHE_DISABLE) & ~CR0_NOT_WRITE_THROUGH);
	wbinvd();
	arch_cpu_global_tlb_invalidate();

	if (sHasMTRR && mtrrs_differ(context)) {
		x86_write_msr(IA32_MSR_MTRR_DEFAULT_TYPE,
			context->mtrr_default & ~kMTRREnable);
		if (sHasFixedMTRRs) {
			for (size_t i = 0; i < B_COUNT_OF(kFixedMTRRs); i++)
				x86_write_msr(kFixedMTRRs[i], context->mtrr_fixed[i]);
		}
		for (uint32 i = 0; i < sVariableMTRRs; i++) {
			x86_write_msr(IA32_MSR_MTRR_PHYSICAL_BASE_0 + 2 * i,
				context->mtrr_base[i]);
			x86_write_msr(IA32_MSR_MTRR_PHYSICAL_MASK_0 + 2 * i,
				context->mtrr_mask[i]);
		}
		x86_write_msr(IA32_MSR_MTRR_DEFAULT_TYPE, context->mtrr_default);
	}
	if (sHasPAT)
		x86_write_msr(IA32_MSR_PAT, context->pat);

	wbinvd();
	arch_cpu_global_tlb_invalidate();
	x86_write_cr0(cr0);
}


static void
save_registers(x86_suspend_context* context, int32 cpu)
{
	context->star = x86_read_msr(IA32_MSR_STAR);
	context->lstar = x86_read_msr(IA32_MSR_LSTAR);
	context->cstar = x86_read_msr(IA32_MSR_CSTAR);
	context->fmask = x86_read_msr(IA32_MSR_FMASK);
	context->sysenter_cs = x86_read_msr(IA32_MSR_SYSENTER_CS);
	context->sysenter_esp = x86_read_msr(IA32_MSR_SYSENTER_ESP);
	context->sysenter_eip = x86_read_msr(IA32_MSR_SYSENTER_EIP);
	if (sHasPAT)
		context->pat = x86_read_msr(IA32_MSR_PAT);
	if (sHasTSCAux)
		context->tsc_aux = x86_read_msr(IA32_MSR_TSC_AUX);
	context->acpi_processor_id = gCPU[cpu].arch.acpi_processor_id;

	for (size_t i = 0; i < kKeptRegisterCount; i++) {
		context->kept_valid[i] = x86_read_msr_safe(kKeptRegisters[i],
			&context->kept[i]) == B_OK;
	}
	save_mtrrs(context);
}


/*!	Called by r5_suspend_asm.S on a processor that comes back, on its own stack
	and page tables, with interrupts off.
*/
extern "C" void
x86_suspend_restore_cpu(x86_suspend_context* context)
{
	int32 cpu = context - sContexts;
	if (cpu != 0 && !r5_park_start_answer(&sParkState[cpu]))
		halt_for_good();
			// too late: the boot processor is about to start this one again
	// From here on it is not reset any more: below it takes locks.
	*progress() = 4;

	if (sSlept) {
		// The TSC started again while the computer slept. Go on where the
		// boot processor stopped, so system_time() never goes back. The
		// adjustment register moves every TSC by exactly the same number;
		// writing the TSC itself adds the time the write takes.
		if (cpu == 0) {
			uint64 now = x86_read_msr(IA32_MSR_TSC);
			sTSCDelta = now < context->tsc ? context->tsc - now : 0;
		}
		// (a processor comes here once, also when it was started twice)
		if (sTSCDelta != 0) {
			const uint32 reg = sHasTSCAdjust
				? IA32_MSR_TSC_ADJUST : IA32_MSR_TSC;
			x86_write_msr(reg, x86_read_msr(reg) + sTSCDelta);
		}
	}

	x86_write_msr(IA32_MSR_STAR, context->star);
	x86_write_msr(IA32_MSR_LSTAR, context->lstar);
	x86_write_msr(IA32_MSR_CSTAR, context->cstar);
	x86_write_msr(IA32_MSR_FMASK, context->fmask);
	x86_write_msr(IA32_MSR_SYSENTER_CS, context->sysenter_cs);
	x86_write_msr(IA32_MSR_SYSENTER_ESP, context->sysenter_esp);
	x86_write_msr(IA32_MSR_SYSENTER_EIP, context->sysenter_eip);
	if (sHasTSCAux)
		x86_write_msr(IA32_MSR_TSC_AUX, context->tsc_aux);

	x86_descriptors_resume_percpu(cpu);

	if (gHasXsave)
		xsetbv(0, gXsaveMask);
	asm volatile("fninit");

	restore_memory_types(context);
	x86_cpu_resume_percpu(cpu);
		// the microcode, then what the errata need

	for (size_t i = 0; i < kKeptRegisterCount; i++) {
		uint64 value;
		if (context->kept_valid[i]
			&& x86_read_msr_safe(kKeptRegisters[i], &value) == B_OK
			&& value != context->kept[i]) {
			x86_write_msr_safe(kKeptRegisters[i], context->kept[i]);
		}
	}

	apic_per_cpu_init(NULL, cpu);
	gCPU[cpu].arch.acpi_processor_id = context->acpi_processor_id;
}


//	#pragma mark - processors


static void
prepare_wakeup_trampoline(uint64 cr3, x86_suspend_context* context)
{
	x86_wakeup_args* args = (x86_wakeup_args*)low_page_address(kArgsPage);
	memset(args, 0, B_PAGE_SIZE);

	// Copy the trampoline code and point it to its arguments.
	size_t codeSize = (addr_t)x86_wakeup_trampoline_end
		- (addr_t)x86_wakeup_trampoline;
	void* code = low_page_address(kCodePage);
	memcpy(code, (const void*)x86_wakeup_trampoline, codeSize);
	uint32 argsAddress = (uint32)low_page(kArgsPage);
	memcpy((uint8*)code + ((addr_t)x86_wakeup_trampoline_args
		- (addr_t)x86_wakeup_trampoline), &argsAddress, sizeof(argsAddress));

	// The temporary page tables identity map the first 2 MB and share the
	// kernel half with the kernel page tables.
	uint64* pageDirectory = (uint64*)low_page_address(kPageDirectoryPage);
	memset(pageDirectory, 0, B_PAGE_SIZE);
	pageDirectory[0] = kPagePresent | kPageWritable | kPageLarge;

	uint64* pdpt = (uint64*)low_page_address(kPDPTPage);
	memset(pdpt, 0, B_PAGE_SIZE);
	pdpt[0] = low_page(kPageDirectoryPage) | kPagePresent | kPageWritable;

	uint64* pml4 = (uint64*)low_page_address(kPML4Page);
	const uint64* kernelPML4
		= (const uint64*)(KERNEL_PMAP_BASE + (cr3 & kPageAddressMask));
	memset(pml4, 0, B_PAGE_SIZE);
	pml4[0] = low_page(kPDPTPage) | kPagePresent | kPageWritable;
	memcpy(pml4 + 256, kernelPML4 + 256, 256 * sizeof(uint64));

	args->trampoline = low_page(kCodePage);
	args->gdtr32 = argsAddress + offsetof(x86_wakeup_args, gdt_limit);
	args->pml4 = low_page(kPML4Page);
	args->entry = (addr_t)x86_resume_entry;
	args->context = (addr_t)context;
	args->stack = argsAddress + B_PAGE_SIZE - 32;
		// below the progress byte

	args->gdt_limit = sizeof(args->gdt) - 1;
	args->gdt_base = argsAddress + offsetof(x86_wakeup_args, gdt);
	args->gdt[0] = 0;
	args->gdt[1] = 0x00cf9a000000ffffULL;	// 32 bit code
	args->gdt[2] = 0x00cf92000000ffffULL;	// data
	args->gdt[3] = 0x00af9a000000ffffULL;	// 64 bit code
	memory_write_barrier();
}


/*!	Called by cpu_idle() while gSleepParkRequest is set, with interrupts off:
	in the idle thread, outside of any interrupt, without a lock. Returns when
	the processor goes on with its work.
*/
void
arch_sleep_park(void)
{
	int32 cpu = smp_get_current_cpu();
	if (cpu == 0 || atomic_get(&sParkState[cpu]) != R5_PARK_ASKED)
		return;

	x86_suspend_context* context = &sContexts[cpu];
	save_registers(context, cpu);

	if (x86_suspend_save_context(context) == 0) {
		wbinvd();
			// S3 keeps the memory, not the caches
		if (!r5_park_answer(&sParkState[cpu]))
			return;
				// too late: the boot processor went on without this sleep
		halt_for_good();
	}

	// Restarted through the trampoline and x86_suspend_restore_cpu()
	atomic_set(&sParkState[cpu], R5_PARK_RUNNING);

	// The APIC timer is stopped; get it going again, so the timers that are
	// due run.
	arch_timer_set_hardware_timer(1000);
}


/*!	Parks every other processor. With an error, those that did park are in the
	state R5_PARK_PARKED and have to be restarted; none is still on its way.
	Interrupts are off here.
*/
static status_t
park_cpus(int32 cpuCount)
{
	for (int32 cpu = 1; cpu < cpuCount; cpu++)
		atomic_set(&sParkState[cpu], R5_PARK_ASKED);
	atomic_set(&gSleepParkRequest, 1);

	status_t status = B_OK;
	bigtime_t end = system_time() + kParkLimit;
	for (int32 cpu = 1; cpu < cpuCount; cpu++) {
		bigtime_t ask = 0;
		while (atomic_get(&sParkState[cpu]) == R5_PARK_ASKED) {
			bigtime_t now = system_time();
			if (now > end) {
				if (r5_park_cancel(&sParkState[cpu])) {
					INFO("processor %" B_PRId32 " did not stop\n", cpu);
					status = B_TIMED_OUT;
				}
				break;
			}
			if (now >= ask) {
				// The interrupt gets it out of its halt. More than one: the
				// first can come between its look at the request and the halt.
				arch_smp_send_ici(cpu);
				ask = now + kAskInterval;
			}
			// Interrupts are off, and that processor may wait for an answer to
			// a message. acquire_spinlock() does the same while it waits.
			smp_intercpu_interrupt_handler(0);
			cpu_pause();
		}
	}
	atomic_set(&gSleepParkRequest, 0);
	return status;
}


static bool
wait_for_delivery()
{
	bigtime_t end = system_time() + kDeliveryLimit;
	while (!apic_interrupt_delivered()) {
		if (system_time() > end)
			return false;
		cpu_pause();
	}
	return true;
}


/*!	Whether \a cpu answered in time. If not, its start is taken back: it will
	halt instead of going on.
*/
static bool
wait_for_start(int32 cpu)
{
	bigtime_t end = system_time() + kRestartLimit;
	while (atomic_get(&sParkState[cpu]) == R5_PARK_STARTING) {
		if (system_time() > end)
			return !r5_park_start_cancel(&sParkState[cpu]);
		cpu_pause();
	}
	return true;
}


/*!	Whether \a cpu, which answered, goes on with its work in time. */
static bool
wait_until_running(int32 cpu)
{
	bigtime_t end = system_time() + kRestoreLimit;
	while (atomic_get(&sParkState[cpu]) != R5_PARK_RUNNING) {
		if (system_time() > end)
			return false;
		cpu_pause();
	}
	return true;
}


/*!	Starts a parked processor with INIT and STARTUP, as at boot. B_BUSY: it
	started and then hangs, maybe with the lock of dprintf().
*/
static status_t
start_cpu(int32 cpu)
{
	x86_suspend_context* context = &sContexts[cpu];
	uint32 apicID = x86_get_cpu_apic_id(cpu);

	for (int32 attempt = 0; attempt < kRestartTries; attempt++) {
		apic_set_interrupt_command(apicID, APIC_TRIGGER_MODE_LEVEL
			| APIC_INTR_COMMAND_1_ASSERT | APIC_DELIVERY_MODE_INIT);
		bool delivered = wait_for_delivery();
		spin(200);
		apic_set_interrupt_command(apicID,
			APIC_TRIGGER_MODE_LEVEL | APIC_DELIVERY_MODE_INIT);
		delivered &= wait_for_delivery();
		spin(10000);

		// After the reset: on a second try the processor could still be using
		// the pages and the state of the first one before it.
		prepare_wakeup_trampoline(context->cr3, context);
		atomic_set(&sParkState[cpu], R5_PARK_STARTING);

		for (int32 i = 0; i < 2; i++) {
			apic_set_interrupt_command(apicID, APIC_DELIVERY_MODE_STARTUP
				| (uint32)(low_page(kCodePage) >> 12));
			spin(200);
			delivered &= wait_for_delivery();
			if (*progress() != 0)
				break;
				// it runs: a second STARTUP would restart it halfway
		}

		if (wait_for_start(cpu))
			return wait_until_running(cpu) ? B_OK : B_BUSY;
		INFO("processor %" B_PRId32 " did not start again (try %" B_PRId32
			", progress %u%s)\n", cpu, attempt + 1, *progress(),
			delivered ? "" : ", interrupt not delivered");
	}
	return B_TIMED_OUT;
}


/*!	Restarts the parked processors, or with \a all every other one: after S3
	they all need it, whatever the memory says about them. The kernel cannot
	run without one it counts on: each message to all processors would wait for
	it for ever. So when one stays away after all tries the computer restarts.
	What was open is on disk, and the next start sees the mark of the failed
	wake.
*/
static void
restart_cpus(int32 cpuCount, bool all)
{
	for (int32 cpu = 1; cpu < cpuCount; cpu++) {
		if (!all && atomic_get(&sParkState[cpu]) != R5_PARK_PARKED)
			continue;
		status_t status = start_cpu(cpu);
		if (status == B_BUSY) {
			// No log first: this processor could wait for ever for that lock.
			// The reset through port 0xcf9, as in arch_cpu_shutdown().
			out8(0x02, 0xcf9);
			spin(50000);
			out8(0x06, 0xcf9);
			spin(50000);
			out8(0x0e, 0xcf9);
			spin(50000);
		}
		if (status != B_OK) {
			INFO("processor %" B_PRId32 " is lost, restarting the computer\n",
				cpu);
			arch_cpu_shutdown(true);
			panic("sleep: processor %" B_PRId32 " did not come back", cpu);
		}
	}
	for (int32 cpu = 1; cpu < cpuCount; cpu++)
		arch_smp_send_ici(cpu);
			// for a message that came while it was parked
}


//	#pragma mark - the sleep


/*!	Sets SCI_EN in the PM1 control registers when the firmware left it clear
	on the way back. The embedded controller then still belongs to the
	firmware, and the first command to it in _WAK can hang the computer.
	Linux sets it here, too (acpi_suspend_enter()).
*/
static void
enable_sci_after_wake()
{
	void* table;
	if (sACPI->get_table("FACP", 0, &table) != B_OK)
		return;

	// PM1a_CNT_BLK and PM1b_CNT_BLK, I/O ports
	uint32 blocks[2];
	memcpy(blocks, (uint8*)table + 64, sizeof(blocks));
	for (size_t i = 0; i < B_COUNT_OF(blocks); i++) {
		if (blocks[i] == 0 || blocks[i] > 0xffff)
			continue;
		uint16 value = in16(blocks[i]);
		if ((value & 1) == 0)
			out16(value | 1, blocks[i]);
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//	#pragma mark - ACPI NVS memory


/*!	Whether the firmware loses its ACPI NVS memory in S3. Its year tells, or
	the line "acpi_nvs true" or "acpi_nvs false" in the settings of the sleep,
	for a computer that is an exception.
*/
static bool
firmware_loses_nvs()
{
	void* settings = load_driver_settings("sleep");
	if (settings != NULL) {
		const char* value = get_driver_parameter(settings, "acpi_nvs", NULL,
			NULL);
		bool keep = get_driver_boolean_parameter(settings, "acpi_nvs", false,
			true);
		unload_driver_settings(settings);
		if (value != NULL)
			return keep;
	}

	int32 year = 0;
	smbios_module_info* smbios;
	if (get_module(SMBIOS_MODULE_NAME, (module_info**)&smbios) == B_OK) {
		year = r5_firmware_year(smbios->firmware_date());
		put_module(SMBIOS_MODULE_NAME);
	}
	return year <= R5_ACPI_NVS_LAST_YEAR;
}


/*!	Gets the memory for the copy, while it can still be had. */
static status_t
prepare_nvs(char* reason, size_t size)
{
	MutexLocker locker(sNVSLock);
	if (!firmware_loses_nvs()) {
		free(sNVSCopy);
		sNVSCopy = NULL;
		return B_OK;
	}
	if (sNVSCopy != NULL)
		return B_OK;

	sNVS = (const r5_acpi_nvs_args*)get_boot_item(R5_ACPI_NVS_BOOT_ITEM, NULL);
	uint64 total;
	if (!r5_acpi_nvs_is_complete(sNVS, kNVSLimit, &total)) {
		strlcpy(reason, "the boot loader did not say where the firmware keeps "
			"its memory", size);
		return B_NOT_SUPPORTED;
	}
	if (total == 0)
		return B_OK;
	sNVSCopy = (uint8*)malloc(total);
	if (sNVSCopy == NULL) {
		strlcpy(reason, "there is not enough memory to keep the firmware's",
			size);
		return B_NO_MEMORY;
	}
	INFO("keeps %" B_PRIu64 " bytes of the firmware's memory in %" B_PRIu32
		" ranges\n", total, sNVS->count);
	return B_OK;
}


/*!	Saves it after the firmware's _PTS, and puts it back before its _WAK. */
static void
copy_nvs(bool restore)
{
	if (sNVSCopy == NULL)
		return;
	uint8* copy = sNVSCopy;
	for (uint32 i = 0; i < sNVS->count; i++) {
		void* memory = (void*)(KERNEL_PMAP_BASE + sNVS->ranges[i].start);
		size_t size = sNVS->ranges[i].size;
		if (restore)
			memcpy(memory, copy, size);
		else
			memcpy(copy, memory, size);
		copy += size;
	}
	INFO("the firmware's memory is %s\n", restore ? "put back" : "kept");
}
// SPDX-SnippetEnd


//	#pragma mark -


status_t
arch_sleep_init(struct kernel_args* args)
{
	STATIC_ASSERT(offsetof(x86_suspend_context, gdtr) == 128);
	STATIC_ASSERT(sizeof(x86_wakeup_args) < kProgressOffset - 256);

	// Set by the boot loader (arch_smp.cpp for EFI, mmu.cpp for BIOS); 0
	// from an older loader
	sLowPages = args->arch_args.sleep_low_pages;
	if (sLowPages % B_PAGE_SIZE != 0 || sLowPages < 0x1000
		|| sLowPages + R5_SLEEP_LOW_PAGES * B_PAGE_SIZE > 0xa0000) {
		sLowPages = 0;
	}

	cpuid_info info;
	get_current_cpuid(&info, 0, 0);
	if (info.eax_0.max_eax >= 7) {
		get_current_cpuid(&info, 7, 0);
		sHasTSCAdjust = (info.regs.ebx & (1 << 1)) != 0;
	}
	sHasPAT = x86_check_feature(IA32_FEATURE_PAT, FEATURE_COMMON);
	sHasTSCAux = x86_check_feature(IA32_FEATURE_AMD_EXT_RDTSCP,
			FEATURE_EXT_AMD)
		|| x86_check_feature(IA32_FEATURE_RDPID, FEATURE_7_ECX);
	sHasMTRR = x86_check_feature(IA32_FEATURE_MTRR, FEATURE_COMMON);
	if (sHasMTRR) {
		uint64 capabilities = x86_read_msr(IA32_MSR_MTRR_CAPABILITIES);
		sVariableMTRRs = capabilities & 0xff;
		sHasFixedMTRRs = (capabilities & kMTRRFixedSupported) != 0;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Once, before the first sleep: the methods for it do not change.
	acpi_module_info* acpi;
	if ((cpu_sleep_flags() & R5_POWER_F_S3) != 0
		&& get_module(B_ACPI_MODULE_NAME, (module_info**)&acpi) == B_OK) {
		sWakeSources = acpi->get_wake_sources(ACPI_POWER_STATE_SLEEP_S3)
			& R5_WAKE_CHOICES;
		put_module(B_ACPI_MODULE_NAME);
	}
	// SPDX-SnippetEnd
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
uint32
arch_sleep_wake_sources(void)
{
	return sWakeSources;
}
// SPDX-SnippetEnd


status_t
arch_sleep_check(char* reason, size_t size)
{
	if (sLowPages == 0) {
		strlcpy(reason, "the boot loader set no low memory aside", size);
		return B_NOT_SUPPORTED;
	}
	if (sVariableMTRRs > kMaxVariableMTRRs) {
		strlcpy(reason, "the processor has too many MTRRs", size);
		return B_NOT_SUPPORTED;
	}
	if (!apic_available() || strcmp(r5_timer_name(), "APIC") != 0) {
		snprintf(reason, size, "the %s timer cannot sleep", r5_timer_name());
		return B_NOT_SUPPORTED;
	}

	if (!ioapic_in_use()) {
		strlcpy(reason, "the interrupts do not go through an I/O APIC", size);
		return B_NOT_SUPPORTED;
			// the old controllers are masked after a wake
	}
	if ((x86_read_cr4() & IA32_CR4_LA57) != 0) {
		strlcpy(reason, "the processor uses five levels of page tables", size);
		return B_NOT_SUPPORTED;
			// the way back (r5_suspend_asm.S) builds four
	}

	acpi_module_info* acpi;
	if (get_module(B_ACPI_MODULE_NAME, (module_info**)&acpi) != B_OK) {
		strlcpy(reason, "there is no ACPI", size);
		return B_NOT_SUPPORTED;
	}
	acpi_handle handle;
	status_t status = acpi->get_handle(NULL, "\\_S3_", &handle);
	put_module(B_ACPI_MODULE_NAME);
	if (status != B_OK) {
		strlcpy(reason, "the firmware has no S3", size);
		return B_NOT_SUPPORTED;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return prepare_nvs(reason, size);
	// SPDX-SnippetEnd
}


status_t
arch_sleep_enter(uint32 wakeAfter)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Its reference is the kernel's: the lock of the modules can be with a
	// thread that waits for a disk, and the disks sleep.
	sACPI = r5_sleep_acpi();
	if (sACPI == NULL)
		return B_NOT_SUPPORTED;
	// SPDX-SnippetEnd

	Thread* thread = thread_get_current_thread();
	int32 cpuCount = smp_get_num_cpus();

	// Everything runs on the boot processor from here. The others keep
	// taking interrupts, but run only their idle thread.
	bool wasEnabled[SMP_MAX_CPUS] = {};
	for (int32 cpu = 0; cpu < cpuCount; cpu++)
		wasEnabled[cpu] = !gCPU[cpu].disabled;
	if (!wasEnabled[0])
		scheduler_set_cpu_enabled(0, true);
	status_t status = B_OK;
	for (int32 cpu = 1; cpu < cpuCount && status == B_OK; cpu++) {
		if (wasEnabled[cpu])
			status = scheduler_set_cpu_enabled(cpu, false);
	}

	bool pinned = false;
	if (status == B_OK) {
		// Only processor 0 is left, so the next reschedule moves us there.
		for (int32 i = 0; smp_get_current_cpu() != 0 && i < 1000; i++)
			snooze(1000);
		thread_pin_to_current_cpu(thread);
		pinned = true;
		if (smp_get_current_cpu() != 0)
			status = B_BUSY;
	}

	bool armed = false;
	bool prepared = false;
	bool alarm = false;
	if (status == B_OK) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// what may wake the computer: the buttons, and what the Power page
		// says of the lid, the keyboard and the mouse
		sACPI->enable_wake_devices(ACPI_POWER_STATE_SLEEP_S3, true,
			r5_sleep_allowed_sources());
		// SPDX-SnippetEnd
		armed = true;
		if (wakeAfter != 0) {
			alarm = prepare_rtc_alarm(wakeAfter);
			if (!alarm)
				status = B_NOT_SUPPORTED;
					// or nothing might wake it
			INFO("the clock wakes the computer after %" B_PRIu32 " s: %s\n",
				wakeAfter, strerror(status));
		}
	}
	if (status == B_OK) {
		status = sACPI->prepare_sleep_state(ACPI_POWER_STATE_SLEEP_S3,
			(void (*)(void))(addr_t)low_page(kCodePage), 0);
		prepared = true;
			// also after an error: _PTS may have run
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (status != B_OK)
			INFO("the firmware refused to prepare S3\n");
		else
			copy_nvs(false);
		// SPDX-SnippetEnd
	}

	bool slept = false;
	bool entered = false;
	bigtime_t sleepTime = 0;
	bigtime_t wakeTime = 0;
	const char* message = NULL;
	if (status == B_OK) {
		INFO("entering S3 with %" B_PRId32 " processors\n", cpuCount);

		cpu_status state = disable_interrupts();
		status = park_cpus(cpuCount);
		if (status != B_OK) {
			// A message to all processors can have been under way: whoever
			// sent it waits for the ones that stopped already. Once more, after
			// everything ran for a moment.
			INFO("asking the processors once more\n");
			restart_cpus(cpuCount, false);
			restore_interrupts(state);
			snooze(100000);
			state = disable_interrupts();
			status = park_cpus(cpuCount);
		}
		if (status == B_OK) {
			x86_suspend_context* context = &sContexts[0];
			save_registers(context, 0);
			ioapic_suspend();
			prepare_wakeup_trampoline(x86_read_cr3(), context);

			// Each processor wrote its answer after it had emptied its caches.
			// Take these lines over, so that the wbinvd() below writes them.
			for (int32 cpu = 1; cpu < cpuCount; cpu++)
				atomic_set(&sParkState[cpu], R5_PARK_PARKED);

			if (alarm)
				set_rtc_alarm(wakeAfter);
			r5_call_early_sleep_hook(false, &message);

			sSlept = true;
			entered = true;
			sleepTime = system_time();
			context->tsc = x86_read_msr(IA32_MSR_TSC);
			if (x86_suspend_save_context(context) == 0) {
				wbinvd();
				status = sACPI->enter_sleep_state(ACPI_POWER_STATE_SLEEP_S3);
				// It only returns when the computer did not go to sleep.
				if (status == B_OK)
					status = B_ERROR;
				sSlept = false;
			} else {
				slept = true;
				wakeTime = system_time();
			}
		}

		if (slept) {
			// The firmware may have left the old interrupt controllers open.
			out8(0xff, 0x21);
			out8(0xff, 0xa1);

			// Before anything reads the configuration of a PCI device or an
			// ACPI register: _WAK and the methods after it do. An error comes
			// back from the PCI bus manager when it restores the devices.
			r5_call_early_sleep_hook(true, &message);
		}

		restart_cpus(cpuCount, slept);
		sSlept = false;

		if (slept) {
			// Now that every processor an interrupt can go to runs again
			ioapic_resume();
			enable_sci_after_wake();
		}
		if (entered) {
			// Also when the computer did not go to sleep after all: the
			// firmware's registers are set for it.
			sACPI->leave_sleep_state(ACPI_POWER_STATE_SLEEP_S3, true);
		}
		if (slept) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			copy_nvs(true);
			// SPDX-SnippetEnd

			// The button that woke the computer is not a press for the power
			// service. Interrupts are still off, so its handler did not run.
			sACPI->reset_fixed_event(ACPI_EVENT_POWER_BUTTON);
			sACPI->reset_fixed_event(ACPI_EVENT_SLEEP_BUTTON);
			arch_timer_set_hardware_timer(1000);
		}
		restore_interrupts(state);
	}
	if (message != NULL)
		INFO("%s\n", message);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (slept)
		r5_restore_irq_links(sACPI);
	if (armed)
		sACPI->enable_wake_devices(ACPI_POWER_STATE_SLEEP_S3, false, 0);
	// SPDX-SnippetEnd
	if (prepared)
		sACPI->leave_sleep_state(ACPI_POWER_STATE_SLEEP_S3, false);
	if (slept)
		rtc_resync_from_hardware(sleepTime, wakeTime);
	if (alarm)
		disarm_rtc_alarm();

	if (pinned)
		thread_unpin_from_current_cpu(thread);
	for (int32 cpu = 1; cpu < cpuCount; cpu++) {
		if (wasEnabled[cpu])
			scheduler_set_cpu_enabled(cpu, true);
	}
	if (!wasEnabled[0])
		scheduler_set_cpu_enabled(0, false);

	INFO("%s\n", slept ? "awake again after S3" : "did not sleep");
	return slept ? B_OK : status;
}
