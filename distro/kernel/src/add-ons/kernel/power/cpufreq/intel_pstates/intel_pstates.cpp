/*
 * Copyright 2020, Jérôme Duval, jerome.duval@gmail.com.
 * Copyright 2013, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, <pdziepak@quarnos.org>
 */

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */
// SPDX-SnippetEnd


#include <cpufreq.h>
#include <KernelExport.h>
#include <new>

#include <arch_cpu.h>
#include <cpu.h>
#include <smp.h>
#include <util/AutoLock.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// MSR access that survives a #GP (issue #5259)
#include <arch/x86/r5_msr.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <r5_power_profile.h>


// Version 2 of the cpufreq interface: the profile (docs/POWER.md, section 4)
#define INTEL_PSTATES_MODULE_NAME \
	CPUFREQ_MODULES_PREFIX "/intel_pstates" CPUFREQ_MODULE_V2_SUFFIX

// The energy-performance preference of HWP (Intel SDM vol. 3B, 15.4.4): 0
// is the highest performance, 0xff the most energy efficient, 0x80 the
// balance. Power saver leans toward energy: halfway between the balance and
// the energy end. The energy-performance bias (EPB) is the same scale from
// 0 to 15.
static const uint8 kHWPEPPPerformance = 0x00;
static const uint8 kHWPEPPBalance = 0x80;
static const uint8 kHWPEPPEnergy = 0xff;
static const uint8 kHWPEPP[R5_POWER_PROFILE_COUNT] = {
	(kHWPEPPBalance + kHWPEPPEnergy) / 2,
	kHWPEPPBalance,
	kHWPEPPPerformance
};
static const uint8 kEPBEnergy = 0xf;
static const uint8 kEPB[R5_POWER_PROFILE_COUNT] = {
	kEPBEnergy,
	kEPBEnergy / 2,
	0
};

static int32 sProfile = R5_POWER_PROFILE_PERFORMANCE;
// SPDX-SnippetEnd


const int kMinimalInterval = 50000;

static uint16 sMinPState;
static uint16 sMaxPState;
static uint16 sBoostPState;
static bool sHWPActive;
static bool sHWPEPP;
static uint8 sHWPLowest;
static uint8 sHWPGuaranteed;
static uint8 sHWPEfficient;
static uint8 sHWPHighest;
static bool sHWPPackage;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Set by set_normal_pstate() when a CPU refused one of the P-state MSRs.
static int32 sMSRRefused;
// IA32_MISC_PWR_MGMT and IA32_POWER_CTL, as Linux names them
// (arch/x86/include/asm/msr-index.h)
static const uint32 kMSRMiscPowerManagement = 0x1aa;
static const uint32 kMSRPowerControl = 0x1fc;
static const uint64 kPowerControlDECEnable = 1ULL << 27;
// Bits 8 and 18 of IA32_MISC_PWR_MGMT: the firmware controls the P-states
// out of band (intel_pstate.c, BITMASK_OOB)
static const uint64 kMiscPowerOutOfBand = (1ULL << 8) | (1ULL << 18);
// SPDX-SnippetEnd

static bool sAvoidBoost;


struct CPUEntry {
				CPUEntry();

	uint16		fCurrentPState;

	bigtime_t	fLastUpdate;

	uint64		fPrevAperf;
	uint64		fPrevMperf;
} CACHE_LINE_ALIGN;
static CPUEntry* sCPUEntries;


CPUEntry::CPUEntry()
	:
	fCurrentPState(sMinPState - 1),
	fLastUpdate(0)
{
}


static void set_normal_pstate(void* /* dummy */, int cpu);


static void
pstates_set_scheduler_mode(scheduler_mode mode)
{
	sAvoidBoost = mode == SCHEDULER_MODE_POWER_SAVING;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// what the scheduler modes always meant here: power saving keeps the
	// processor below its boost, low latency allows it
	atomic_set(&sProfile, sAvoidBoost
		? R5_POWER_PROFILE_SAVER : R5_POWER_PROFILE_PERFORMANCE);
	// SPDX-SnippetEnd
	if (sHWPActive)
		call_all_cpus(set_normal_pstate, NULL);
}


static int
measure_pstate(CPUEntry* entry)
{
	InterruptsLocker locker;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	uint64 mperf;
	uint64 aperf;
	if (x86_read_msr_safe(IA32_MSR_MPERF, &mperf) != B_OK
		|| x86_read_msr_safe(IA32_MSR_APERF, &aperf) != B_OK) {
		atomic_set(&sMSRRefused, 1);
		return sMinPState;
	}
	// SPDX-SnippetEnd

	locker.Unlock();

	if (mperf == 0 || mperf == entry->fPrevMperf)
		return sMinPState;

	int oldPState = sMaxPState * (aperf - entry->fPrevAperf)
		/ (mperf - entry->fPrevMperf);
	oldPState = min_c(max_c(oldPState, sMinPState), sBoostPState);
	entry->fPrevAperf = aperf;
	entry->fPrevMperf = mperf;

	return oldPState;
}


static inline void
set_pstate(uint16 pstate)
{
	CPUEntry* entry = &sCPUEntries[smp_get_current_cpu()];
	pstate = min_c(max_c(sMinPState, pstate), sBoostPState);

	if (entry->fCurrentPState != pstate) {
		entry->fLastUpdate = system_time();
		entry->fCurrentPState = pstate;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (x86_write_msr_safe(IA32_MSR_PERF_CTL, pstate << 8) != B_OK)
			atomic_set(&sMSRRefused, 1);
		// SPDX-SnippetEnd
	}
}


static status_t
pstates_increase_performance(int delta)
{
	CPUEntry* entry = &sCPUEntries[smp_get_current_cpu()];

	if (sHWPActive)
		return B_NOT_SUPPORTED;

	if (system_time() - entry->fLastUpdate < kMinimalInterval)
		return B_OK;

	int pState = measure_pstate(entry);
	pState += (sBoostPState - pState) * delta / kCPUPerformanceScaleMax;

	if (sAvoidBoost && pState < (sMaxPState + sBoostPState) / 2)
		pState = min_c(pState, sMaxPState);

	set_pstate(pState);
	return B_OK;
}


static status_t
pstates_decrease_performance(int delta)
{
	CPUEntry* entry = &sCPUEntries[smp_get_current_cpu()];

	if (sHWPActive)
		return B_NOT_SUPPORTED;

	if (system_time() - entry->fLastUpdate < kMinimalInterval)
		return B_OK;

	int pState = measure_pstate(entry);
	pState -= (pState - sMinPState) * delta / kCPUPerformanceScaleMax;

	set_pstate(pState);
	return B_OK;
}


static bool
is_cpu_model_supported(cpu_ent* cpu)
{
	uint8 model = cpu->arch.model + (cpu->arch.extended_model << 4);

	if (cpu->arch.vendor != VENDOR_INTEL)
		return false;

	if (cpu->arch.family != 6)
		return false;

	if (x86_check_feature(IA32_FEATURE_HWP, FEATURE_6_EAX))
		return true;

	const uint8 kSupportedFamily6Models[] = {
		0x2a, 0x2d, 0x3a, 0x3c, 0x3d, 0x3e, 0x3f, 0x45, 0x46, 0x47, 0x4a,
		0x4d, 0x4e, 0x4f, 0x55, 0x56, 0x57, 0x5a, 0x5c, 0x5e, 0x5f, 0x75,
		0x7a, 0x85
	};
	/* TODO: support Atom Silvermont and Airmont: 0x37, 0x4c */
	const int kSupportedFamily6ModelsCount
		= sizeof(kSupportedFamily6Models) / sizeof(uint8);

	int i;
	for (i = 0; i < kSupportedFamily6ModelsCount; i++) {
		if (model == kSupportedFamily6Models[i])
			break;
	}

	return i != kSupportedFamily6ModelsCount;
}


static void
set_normal_pstate(void* /* dummy */, int cpu)
{
	if (sHWPActive) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The order of intel_pstate_hwp_enable() in Linux: the notification
		// interrupt off, then HWP on, and only then the other HWP registers
		// (the Intel SDM allows those only after HWP is enabled). A CPU that
		// refuses one of them leaves this CPU as it is; init_pstates() then
		// does not load the module.
		if (x86_check_feature(IA32_FEATURE_HWP_NOTIFY, FEATURE_6_EAX)
			&& x86_write_msr_safe(IA32_MSR_HWP_INTERRUPT, 0) != B_OK) {
			atomic_set(&sMSRRefused, 1);
			return;
		}
		uint64 hwpRequest;
		uint64 caps;
		if (x86_write_msr_safe(IA32_MSR_PM_ENABLE, 1) != B_OK
			|| x86_read_msr_safe(IA32_MSR_HWP_REQUEST, &hwpRequest) != B_OK
			|| x86_read_msr_safe(IA32_MSR_HWP_CAPABILITIES, &caps) != B_OK) {
			atomic_set(&sMSRRefused, 1);
			return;
		}
		// SPDX-SnippetEnd
		sHWPLowest = IA32_HWP_CAPS_LOWEST_PERFORMANCE(caps);
		sHWPEfficient = IA32_HWP_CAPS_EFFICIENT_PERFORMANCE(caps);
		sHWPGuaranteed = IA32_HWP_CAPS_GUARANTEED_PERFORMANCE(caps);
		sHWPHighest = IA32_HWP_CAPS_HIGHEST_PERFORMANCE(caps);

		hwpRequest &= ~IA32_HWP_REQUEST_DESIRED_PERFORMANCE;
		hwpRequest &= ~IA32_HWP_REQUEST_ACTIVITY_WINDOW;

		hwpRequest &= ~IA32_HWP_REQUEST_MINIMUM_PERFORMANCE;
		hwpRequest |= sHWPLowest;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// docs/POWER.md, section 4: Power saver stays at the guaranteed
		// level and leans toward energy; Balanced and Performance allow
		// the boost. The levels come from this CPU's capabilities.
		int32 profile = atomic_get(&sProfile);
		if (profile < 0 || profile >= R5_POWER_PROFILE_COUNT)
			profile = R5_POWER_PROFILE_PERFORMANCE;
		uint64 maximum = profile == R5_POWER_PROFILE_SAVER
			? IA32_HWP_CAPS_GUARANTEED_PERFORMANCE(caps)
			: IA32_HWP_CAPS_HIGHEST_PERFORMANCE(caps);
		// SPDX-SnippetEnd

		hwpRequest &= ~IA32_HWP_REQUEST_MAXIMUM_PERFORMANCE;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		hwpRequest |= maximum << 8;
		// SPDX-SnippetEnd

		if (x86_check_feature(IA32_FEATURE_HWP_EPP, FEATURE_6_EAX)) {
			hwpRequest &= ~IA32_HWP_REQUEST_ENERGY_PERFORMANCE_PREFERENCE;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			hwpRequest |= (uint64)kHWPEPP[profile] << 24;
			// SPDX-SnippetEnd
		} else if (x86_check_feature(IA32_FEATURE_EPB, FEATURE_6_ECX)) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			// The bias is a hint: a CPU that refuses it keeps its own.
			uint64 perfBias;
			if (x86_read_msr_safe(IA32_MSR_ENERGY_PERF_BIAS, &perfBias)
					== B_OK) {
				perfBias &= ~(0xfULL << 0);
				perfBias |= (uint64)kEPB[profile] << 0;
				x86_write_msr_safe(IA32_MSR_ENERGY_PERF_BIAS, perfBias);
			}
			// SPDX-SnippetEnd
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		status_t written;
		if (sHWPPackage) {
			written = x86_write_msr_safe(IA32_MSR_HWP_REQUEST, hwpRequest
				| IA32_HWP_REQUEST_PACKAGE_CONTROL);
			if (written == B_OK) {
				written = x86_write_msr_safe(IA32_MSR_HWP_REQUEST_PKG,
					hwpRequest);
			}
		} else
			written = x86_write_msr_safe(IA32_MSR_HWP_REQUEST, hwpRequest);
		if (written != B_OK) {
			atomic_set(&sMSRRefused, 1);
			return;
		}
		// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		uint64 actual = 0;
		x86_read_msr_safe(IA32_MSR_HWP_REQUEST, &actual);
		dprintf("R5 HWP: cpu %d profile %" B_PRId32 " caps 0x%08" B_PRIx64
			" request 0x%08" B_PRIx64 " epp %" B_PRIu64 " min %" B_PRIu64
			" max %" B_PRIu64 "\n", cpu, profile, caps & 0xffffffff,
			actual & 0xffffffff, (actual >> 24) & 0xff, actual & 0xff,
			(actual >> 8) & 0xff);
		// SPDX-SnippetEnd
	} else {
		measure_pstate(&sCPUEntries[cpu]);
		set_pstate(sMaxPState);
	}
}


static status_t
init_pstates()
{
	if (!x86_check_feature(IA32_FEATURE_MSR, FEATURE_COMMON))
		return B_ERROR;

	if (!x86_check_feature(IA32_FEATURE_APERFMPERF, FEATURE_6_ECX))
		return B_ERROR;

	int32 cpuCount = smp_get_num_cpus();
	for (int32 i = 0; i < cpuCount; i++) {
		if (!is_cpu_model_supported(&gCPU[i]))
			return B_ERROR;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Issue #5259: the decision follows intel_pstate_init() in Linux
	// (drivers/cpufreq/intel_pstate.c). A register this CPU refuses means
	// no module, never a panic.
	uint64 platformInfo;
	if (x86_read_msr_safe(IA32_MSR_PLATFORM_INFO, &platformInfo) != B_OK) {
		dprintf("intel_pstates: MSR_PLATFORM_INFO not readable\n");
		return B_ERROR;
	}
	sHWPEPP = x86_check_feature(IA32_FEATURE_HWP_EPP, FEATURE_6_EAX);
	sHWPActive = false;
	if (x86_check_feature(IA32_FEATURE_HWP, FEATURE_6_EAX)) {
		// intel_pstate_platform_pwr_mgmt_exists(): on these server models
		// the firmware may control the P-states out of band.
		static const uint8 kOutOfBandModels[] = {
			0x4f, 0x55, 0x56, 0x6a, 0x8f, 0xad, 0xae, 0xaf, 0xb6, 0xcf, 0xdd
		};
		cpu_ent* cpu = &gCPU[0];
		uint8 model = cpu->arch.model + (cpu->arch.extended_model << 4);
		for (size_t i = 0; i < B_COUNT_OF(kOutOfBandModels); i++) {
			uint64 misc = 0;
			if (model == kOutOfBandModels[i]
				&& x86_read_msr_safe(kMSRMiscPowerManagement, &misc) == B_OK
				&& (misc & kMiscPowerOutOfBand) != 0) {
				dprintf("intel_pstates: P-states controlled by the "
					"platform\n");
				return B_ERROR;
			}
		}

		// intel_pstate_hwp_is_enabled(): HWP that the firmware already
		// enabled cannot be turned off, so it is used even without EPP.
		// Otherwise HWP needs EPP, or Dynamic Efficiency Control
		// (hwp_check_dec()); without them Linux leaves HWP off.
		uint64 pmEnable;
		if (x86_read_msr_safe(IA32_MSR_PM_ENABLE, &pmEnable) != B_OK) {
			dprintf("intel_pstates: IA32_PM_ENABLE not readable\n");
			return B_ERROR;
		}
		uint64 powerControl = 0;
		x86_read_msr_safe(kMSRPowerControl, &powerControl);
		bool forced = (pmEnable & 1) != 0;
		bool dec = (powerControl & kPowerControlDECEnable) != 0;
		sHWPActive = forced || sHWPEPP || dec;
		if (forced)
			dprintf("intel_pstates: HWP enabled by the firmware\n");
	}
	sMinPState = (platformInfo >> 40) & 0xff;
	sMaxPState = (platformInfo >> 8) & 0xff;
	uint64 turboRatio = 0;
	x86_read_msr_safe(IA32_MSR_TURBO_RATIO_LIMIT, &turboRatio);
	sBoostPState = max_c(turboRatio & 0xff, sMaxPState);
	// SPDX-SnippetEnd
	/* x86_check_feature(IA32_FEATURE_HWP_PLR, FEATURE_6_EAX)) */
	sHWPPackage = false;

	dprintf("using Intel P-States: min %" B_PRIu16 ", max %" B_PRIu16
		", boost %" B_PRIu16 "%s\n", sMinPState, sMaxPState, sBoostPState,
		sHWPActive ? ", HWP active" : "");

	if (sMaxPState <= sMinPState || sMaxPState == 0) {
		dprintf("unexpected or invalid Intel P-States limits, aborting\n");
		return B_ERROR;
	}

	sCPUEntries = new(std::nothrow) CPUEntry[cpuCount];
	if (sCPUEntries == NULL)
		return B_NO_MEMORY;

	pstates_set_scheduler_mode(SCHEDULER_MODE_LOW_LATENCY);

	call_all_cpus_sync(set_normal_pstate, NULL);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (atomic_get(&sMSRRefused) != 0) {
		dprintf("intel_pstates: a CPU refused a P-state MSR, not used\n");
		delete[] sCPUEntries;
		sCPUEntries = NULL;
		return B_ERROR;
	}
	// SPDX-SnippetEnd
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static status_t
pstates_set_profile(int32 profile)
{
	if (profile < 0 || profile >= R5_POWER_PROFILE_COUNT)
		return B_BAD_VALUE;

	atomic_set(&sProfile, profile);
	// Without HWP the scheduler moves the P-state between the minimum and
	// the boost; Power saver keeps it below the boost.
	sAvoidBoost = profile == R5_POWER_PROFILE_SAVER;
	call_all_cpus_sync(set_normal_pstate, NULL);
	return B_OK;
}


static uint32
pstates_method()
{
	return sHWPActive
		? R5_POWER_METHOD_INTEL_HWP : R5_POWER_METHOD_INTEL_PSTATE;
}
// SPDX-SnippetEnd


static status_t
uninit_pstates()
{
	call_all_cpus_sync(set_normal_pstate, NULL);
	delete[] sCPUEntries;

	return B_OK;
}


static status_t
std_ops(int32 op, ...)
{
	switch (op) {
		case B_MODULE_INIT:
			return init_pstates();

		case B_MODULE_UNINIT:
			uninit_pstates();
			return B_OK;
	}

	return B_ERROR;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static cpufreq_module_info_v2 sIntelPStates = {
	{
		{
			INTEL_PSTATES_MODULE_NAME,
			0,
			std_ops,
		},

		1.0f,

		pstates_set_scheduler_mode,

		pstates_increase_performance,
		pstates_decrease_performance,
	},

	pstates_set_profile,
	pstates_method
// SPDX-SnippetEnd
};


module_info* modules[] = {
	(module_info*)&sIntelPStates,
	NULL
};

