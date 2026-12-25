/*
 * Copyright 2012-2013, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Yongcong Du <ycdu.vmcore@gmail.com>
 *		Paweł Dziepak, <pdziepak@quarnos.org>
 */


#include <arch_system_info.h>
#include <cpu.h>
#include <debug.h>
#include <smp.h>
#include <thread.h>
#include <util/AutoLock.h>

#include <cpuidle.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <driver_settings.h>
// SPDX-SnippetEnd
#include <KernelExport.h>

#include <stdio.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <stdlib.h>
// SPDX-SnippetEnd


#define CPUIDLE_CSTATE_MAX			8

#define CPUID_MWAIT_ECX_EXTENSIONS			0x1
#define CPUID_MWAIT_ECX_INTERRUPTS_BREAK	0x2
#define CPUID_MWAIT_ECX_SUPPORT (CPUID_MWAIT_ECX_EXTENSIONS | CPUID_MWAIT_ECX_INTERRUPTS_BREAK)

#define MWAIT_INTERRUPTS_BREAK		(1 << 0)

#define X86_CSTATES_MODULE_NAME	CPUIDLE_MODULES_PREFIX "/x86_cstates/v1"

#define BASE_TIME_STEP				500

struct CState {
	uint32	fCode;
	int		fSubStatesCount;
};

static CState sCStates[CPUIDLE_CSTATE_MAX];
static int sCStateCount;

static int sTimeStep = BASE_TIME_STEP;
static bool sEnableWait = false;

static bigtime_t* sIdleTime;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// r5_cstate_stats true in the kernel settings: how often each C-state was
// entered and how long the CPUs stayed in it, a line every 10 s from CPU 0
// (#5614; the same counters as x86_acpi_cstates, which counts per 30 s)
static bool sCStateStats = false;
static int64 sCStateEntries[CPUIDLE_CSTATE_MAX];
static int64 sCStateResidencyUs[CPUIDLE_CSTATE_MAX];
static bigtime_t sCStateLastReport = 0;
// SPDX-SnippetEnd


static inline void
x86_monitor(void* address, uint32 ecx, uint32 edx)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// "memory": the load of the monitored word must stay after MONITOR.
	// MONITOR itself is ordered as a load (Intel SDM Vol. 2, MONITOR).
	asm volatile("monitor" : : "a" (address), "c" (ecx), "d"(edx) : "memory");
	// SPDX-SnippetEnd
}


static inline void
x86_mwait(uint32 eax, uint32 ecx)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// "memory": clearing mwait_polling must stay after MWAIT.
	asm volatile("mwait" : : "a" (eax), "c" (ecx) : "memory");
	// SPDX-SnippetEnd
}


static void
cstates_set_scheduler_mode(scheduler_mode mode)
{
	if (mode == SCHEDULER_MODE_POWER_SAVING) {
		sTimeStep = BASE_TIME_STEP / 4;
		sEnableWait = true;
	} else {
		sTimeStep = BASE_TIME_STEP;
		sEnableWait = false;
	}
}


static void
cstates_idle(void)
{
	ASSERT(thread_get_current_thread()->pinned_to_cpu > 0);
	int32 cpu = smp_get_current_cpu();

	bigtime_t timeStep = sTimeStep;
	bigtime_t idleTime = sIdleTime[cpu];
	int state = min_c(idleTime / timeStep, sCStateCount - 1);

	if(state < 0 || state >= sCStateCount) {
		panic("State %d of CPU %" B_PRId32 " is out of range (0 to %d), "
			"idleTime %" B_PRIdBIGTIME "/%" B_PRIdBIGTIME, state, cpu,
			sCStateCount, idleTime, timeStep);
	}

	int subState = idleTime % timeStep;
	subState *= sCStates[state].fSubStatesCount;
	subState /= timeStep;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (cpu_wants_deepest_idle()) {
		state = sCStateCount - 1;
		subState = sCStates[state].fSubStatesCount - 1;
	}
	// SPDX-SnippetEnd

	ASSERT(subState >= 0 && subState < sCStates[state].fSubStatesCount);

	InterruptsLocker locker;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	cpu_ent* cpuEnt = &gCPU[cpu];
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Akakor
	// SPDX-License-Identifier: MIT
	// With interrupts disabled no call of cpu_block_deep_idle() can slip in
	// between this check and the MWAIT: its interrupt breaks the MWAIT.
	uint32 hint = sCStates[state].fCode | subState;
	if (cpu_deep_idle_blocked()) {
		hint = sCStates[0].fCode;
		state = 0;
			// the statistics count the state that is entered
	}
	// SPDX-SnippetEnd
	bigtime_t start = system_time();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	__atomic_store_n(&cpuEnt->mwait_polling, 1, __ATOMIC_SEQ_CST);
	x86_monitor((void*)&cpuEnt->invoke_scheduler, 0, 0);
	if (__atomic_load_n(&cpuEnt->invoke_scheduler, __ATOMIC_SEQ_CST) == 0)
		x86_mwait(hint, MWAIT_INTERRUPTS_BREAK);
	__atomic_store_n(&cpuEnt->mwait_polling, 0, __ATOMIC_RELEASE);
	// SPDX-SnippetEnd
	bigtime_t delta = system_time() - start;
	locker.Unlock();

	// Negative delta shouldn't happen, but apparently it does...
	if (delta >= 0)
		sIdleTime[cpu] = (idleTime + delta) / 2;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (sCStateStats) {
		atomic_add64(&sCStateEntries[state], 1);
		if (delta > 0)
			atomic_add64(&sCStateResidencyUs[state], delta);
		bigtime_t now = system_time();
		if (cpu == 0 && now - sCStateLastReport >= 10000000LL) {
			sCStateLastReport = now;
			char buf[256];
			int pos = snprintf(buf, sizeof(buf), "R5 C-states (mwait):");
			for (int32 i = 0; i < sCStateCount && pos > 0
					&& (size_t)pos < sizeof(buf) - 1; i++) {
				pos += snprintf(buf + pos, sizeof(buf) - pos,
					" %#" B_PRIx32 "=%" B_PRId64 " (%" B_PRId64 " ms)",
					sCStates[i].fCode, atomic_get64(&sCStateEntries[i]),
					atomic_get64(&sCStateResidencyUs[i]) / 1000);
			}
			dprintf("%s\n", buf);
		}
	}
	// SPDX-SnippetEnd
}


static void
cstates_wait(int32* variable, int32 test)
{
	if (!sEnableWait) {
		arch_cpu_pause();
		return;
	}

	InterruptsLocker _;
	x86_monitor(variable, 0, 0);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (__atomic_load_n(variable, __ATOMIC_SEQ_CST) != test)
		x86_mwait(sCStates[0].fCode, MWAIT_INTERRUPTS_BREAK);
	// SPDX-SnippetEnd
}


static status_t
init_cstates()
{
	if (!x86_check_feature(IA32_FEATURE_EXT_MONITOR, FEATURE_EXT))
		return B_ERROR;

	// we need invariant TSC
	if (!x86_check_feature(IA32_FEATURE_INVARIANT_TSC, FEATURE_EXT_7_EDX))
		return B_ERROR;

	// get C-state data
	cpuid_info cpuid;
	get_current_cpuid(&cpuid, 0, 0);
	uint32 maxBasicLeaf = cpuid.eax_0.max_eax;
	if (maxBasicLeaf < IA32_CPUID_LEAF_MWAIT) {
		dprintf("can't use x86 C-States: no CPUID leaf for MWAIT\n");
		return B_ERROR;
	}

	get_current_cpuid(&cpuid, IA32_CPUID_LEAF_MWAIT, 0);
	uint32 minMonitorLineSize = cpuid.regs.eax & 0xffff;
	//uint32 maxMonitorLineSize = cpuid.regs.ebx & 0xffff;
	uint32 mwaitSubStates = cpuid.regs.edx;
	if (minMonitorLineSize < sizeof(int32)) {
		dprintf("can't use x86 C-States: line size too small\n");
		return B_ERROR;
	}
	if (mwaitSubStates == 0) {
		dprintf("can't use x86 C-States: no MWAIT sub-states\n");
		return B_ERROR;
	}

	// check Enumeration of Monitor-Mwait extensions is supported
	// and check treating interrupts as break-events even when interrupts disabled is supported
	if ((cpuid.regs.ecx & CPUID_MWAIT_ECX_SUPPORT) != CPUID_MWAIT_ECX_SUPPORT) {
		dprintf("can't use x86 C-States: extensions missing\n");
		return B_ERROR;
	}

	cpu_ent* cpu = &gCPU[0];
	uint8 model = cpu->arch.model + (cpu->arch.extended_model << 4);
	if (cpu->arch.vendor == VENDOR_INTEL && cpu->arch.family == 6) {
		// disable C5 and C6 states on Skylake (same as Linux)
		if (model == 0x5e && (mwaitSubStates & (0xf << 28)) != 0)
			mwaitSubStates &= 0xf00fffff;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// r5_max_cstate N in the kernel settings: 0 declines both cpuidle modules
	// so cpu_idle() falls back to arch_cpu_idle() (HLT only); 1 to 7 use
	// MWAIT C-states C1 up to CN (1 = C1, like Linux intel_idle.max_cstate=1),
	// for bisecting hangs that need a deep idle state (#5614). Not set: all.
	int32 maxCState = CPUIDLE_CSTATE_MAX - 1;
	void* settings = load_driver_settings("kernel");
	if (settings != NULL) {
		const char* value = get_driver_parameter(settings, "r5_max_cstate",
			NULL, NULL);
		if (value != NULL) {
			char* end = NULL;
			long wanted = strtol(value, &end, 10);
			if (value[0] == '\0' || *end != '\0'
				|| wanted < 0 || wanted >= CPUIDLE_CSTATE_MAX) {
				dprintf("x86 C-States: r5_max_cstate '%s' ignored (0 to %d)\n",
					value, CPUIDLE_CSTATE_MAX - 1);
			} else if (wanted == 0) {
				dprintf("x86 C-States: r5_max_cstate 0: declining "
					"x86_cstates (HLT only)\n");
				unload_driver_settings(settings);
				return B_ERROR;
			} else {
				maxCState = (int32)wanted;
				dprintf("x86 C-States: r5_max_cstate %" B_PRId32 ": only C1%s\n",
					maxCState, maxCState > 1 ? " and deeper up to that" : "");
			}
		}
		sCStateStats = get_driver_boolean_parameter(settings,
			"r5_cstate_stats", false, false);
		if (sCStateStats) {
			sCStateLastReport = system_time();
			dprintf("x86 C-States: residency stats every 10 s\n");
		}
		unload_driver_settings(settings);
	}
	// SPDX-SnippetEnd

	char cStates[64];
	unsigned int offset = 0;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// air/OS fd995ea4ea: start from an empty list when the module is
	// initialised again
	sCStateCount = 0;
	// SPDX-SnippetEnd
	for (int32 i = 1; i < CPUIDLE_CSTATE_MAX; i++) {
		int32 subStates = (mwaitSubStates >> (i * 4)) & 0xf;
		// no sub-states means the state is not available
		if (subStates == 0)
			continue;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (i > maxCState)
			continue;
		// SPDX-SnippetEnd

		if (offset < sizeof(cStates)) {
			offset += snprintf(cStates + offset, sizeof(cStates) - offset,
					", C%" B_PRId32, i);
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// EAX[7:4] is the C-state minus 1 (Intel SDM, MWAIT: 0 is C1).
		// i is the CPUID nibble (1 = C1). Haiku's original uses the packed
		// table index, sCStateCount * 0x10; that is the same class of bug.
		sCStates[sCStateCount].fCode = (uint32)(i - 1) << 4;
		// SPDX-SnippetEnd
		sCStates[sCStateCount].fSubStatesCount = subStates;
		sCStateCount++;
	}

	if (sCStateCount == 0) {
		dprintf("can't use x86 C-States: none found\n");
		return B_ERROR;
	}

	sIdleTime = new(std::nothrow) bigtime_t[smp_get_num_cpus()];
	if (sIdleTime == NULL)
		return B_NO_MEMORY;
	memset(sIdleTime, 0, sizeof(bigtime_t) * smp_get_num_cpus());

	cstates_set_scheduler_mode(SCHEDULER_MODE_LOW_LATENCY);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// air/OS f6026564c8: also log the deepest MWAIT hint in use
	dprintf("using x86 C-States: C0%s, deepest MWAIT %#" B_PRIx32 "\n",
		cStates, sCStates[sCStateCount - 1].fCode
			| (sCStates[sCStateCount - 1].fSubStatesCount - 1));
	// SPDX-SnippetEnd
	return B_OK;
}


static status_t
uninit_cstates()
{
	delete[] sIdleTime;
	return B_OK;
}


static status_t
std_ops(int32 op, ...)
{
	switch (op) {
		case B_MODULE_INIT:
			return init_cstates();

		case B_MODULE_UNINIT:
			uninit_cstates();
			return B_OK;
	}

	return B_ERROR;
}


static cpuidle_module_info sX86CStates = {
	{
		X86_CSTATES_MODULE_NAME,
		0,
		std_ops,
	},

	0.8f,

	cstates_set_scheduler_mode,

	cstates_idle,
	cstates_wait
};


module_info* modules[] = {
	(module_info*)&sX86CStates,
	NULL
};
