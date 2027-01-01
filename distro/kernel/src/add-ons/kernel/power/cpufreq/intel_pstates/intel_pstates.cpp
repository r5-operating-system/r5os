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
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <driver_settings.h>
// SPDX-SnippetEnd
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
// the ACPI processor handshake (#5614)
#include <arch/x86/r5_acpi_processor.h>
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
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The HWP capabilities are per CPU (CPUEntry::fHWPCaps), as Linux keeps
// them (hwp_cap_cached): one set shared by all CPUs was written by every
// CPU at once (#5614).
// SPDX-SnippetEnd
static bool sHWPPackage;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Counts the P-state and HWP MSR writes a CPU refused. A caller compares
// it before and after its own call to the CPUs, so one refusal does not
// fail every later call (#5614).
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
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Issue #5614, following drivers/cpufreq/intel_pstate.c and
// arch/x86/include/asm/msr-index.h in Linux.
// IA32_MISC_ENABLE bit 38: the firmware turned the turbo off
// (turbo_is_disabled()).
static const uint32 kMSRMiscEnable = 0x1a0;
static const uint64 kMiscEnableTurboDisable = 1ULL << 38;
// Thermal status, per core and per package, and the temperature the
// readouts count down from (Intel SDM vol. 4, table 2-2)
static const uint32 kMSRThermStatus = 0x19c;
static const uint32 kMSRTemperatureTarget = 0x1a2;
static const uint32 kMSRPackageThermStatus = 0x1b1;
static const uint64 kThermReadingValid = 1ULL << 31;
// IA32_HWP_REQUEST bits R5 never sets: package control (bit 42) and the
// "valid" bits 59 to 63, which only mean something next to a package
// request (Intel SDM vol. 3B, 15.4.4.1). Without them every CPU's own
// request is the whole request.
static const uint64 kHWPRequestPackageBits = IA32_HWP_REQUEST_PACKAGE_CONTROL
	| IA32_HWP_REQUEST_ACTIVITY_WINDOW_VALID | IA32_HWP_REQUEST_EPP_VALID
	| IA32_HWP_REQUEST_DESIRED_VALID | IA32_HWP_REQUEST_MAXIMUM_VALID
	| IA32_HWP_REQUEST_MINIMUM_VALID;

// The turbo is off in IA32_MISC_ENABLE: HWP stays at most at the
// guaranteed level, the P-states at most at the maximum (Linux: no_turbo
// follows turbo_disabled)
static bool sTurboDisabled;

// Kernel settings: "r5_intel_no_hwp true" leaves HWP off when the firmware
// did not enable it (Linux: intel_pstate=no_hwp); "r5_thermal_stats true"
// logs the thermal and HWP status every 10 s.
static bool sThermalStats;
static sem_id sThermalStatsSem = -1;
static thread_id sThermalStatsThread = -1;
static int32 sTjMax;
// SPDX-SnippetEnd

static bool sAvoidBoost;


struct CPUEntry {
				CPUEntry();

	uint16		fCurrentPState;

	bigtime_t	fLastUpdate;

	uint64		fPrevAperf;
	uint64		fPrevMperf;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Written only by the CPU itself, in a call_all_cpus() function, and
	// read by the logs after call_all_cpus_sync() returned (#5614).
	uint64		fHWPCaps;
	uint64		fHWPRequest;
	uint64		fHWPRequestBefore;
	uint64		fPMEnableBefore;
	uint64		fHWPStatusBefore;
	uint64		fThermStatus;
	uint64		fPackageThermStatus;
	uint64		fHWPStatus;
	// SPDX-SnippetEnd
} CACHE_LINE_ALIGN;
static CPUEntry* sCPUEntries;


CPUEntry::CPUEntry()
	:
	fCurrentPState(sMinPState - 1),
	fLastUpdate(0)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fHWPCaps = 0;
	fHWPRequest = 0;
	fHWPRequestBefore = 0;
	fPMEnableBefore = 0;
	fHWPStatusBefore = 0;
	fThermStatus = 0;
	fPackageThermStatus = 0;
	fHWPStatus = 0;
	// SPDX-SnippetEnd
}


static void set_normal_pstate(void* /* dummy */, int cpu);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static void set_hwp_request(void* /* dummy */, int cpu);
// SPDX-SnippetEnd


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
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A mode change writes only IA32_HWP_REQUEST, like a policy change in
	// Linux (intel_pstate_hwp_set()); HWP was enabled once at init (#5614).
	if (sHWPActive)
		call_all_cpus(set_hwp_request, NULL);
	// SPDX-SnippetEnd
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
		atomic_add(&sMSRRefused, 1);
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
			atomic_add(&sMSRRefused, 1);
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


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static void
set_normal_pstate(void* /* dummy */, int cpu)
{
	// Only the P-state path: with HWP, enable_hwp() runs once at init and
	// set_hwp_request() on every profile or mode change (#5614).
	measure_pstate(&sCPUEntries[cpu]);
	set_pstate(sMaxPState);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Writes this CPU's IA32_HWP_REQUEST for the profile, from this CPU's own
	capabilities: intel_pstate_hwp_set() in Linux. Runs on the CPU itself,
	with interrupts off: no dprintf() here, the logs come from the caller
	after call_all_cpus_sync().
*/
static void
write_hwp_request(CPUEntry* entry)
{
	uint64 caps = entry->fHWPCaps;
	uint64 hwpRequest;
	if (x86_read_msr_safe(IA32_MSR_HWP_REQUEST, &hwpRequest) != B_OK) {
		atomic_add(&sMSRRefused, 1);
		return;
	}

	hwpRequest &= ~IA32_HWP_REQUEST_DESIRED_PERFORMANCE;
	hwpRequest &= ~IA32_HWP_REQUEST_ACTIVITY_WINDOW;
	if (!sHWPPackage)
		hwpRequest &= ~kHWPRequestPackageBits;

	uint64 minimum = IA32_HWP_CAPS_LOWEST_PERFORMANCE(caps);
	hwpRequest &= ~IA32_HWP_REQUEST_MINIMUM_PERFORMANCE;
	hwpRequest |= minimum;

	// docs/POWER.md, section 4: Power saver stays at the guaranteed
	// level and leans toward energy; Balanced and Performance allow
	// the boost, unless the firmware turned the turbo off.
	int32 profile = atomic_get(&sProfile);
	if (profile < 0 || profile >= R5_POWER_PROFILE_COUNT)
		profile = R5_POWER_PROFILE_PERFORMANCE;
	uint64 maximum = profile == R5_POWER_PROFILE_SAVER || sTurboDisabled
		? IA32_HWP_CAPS_GUARANTEED_PERFORMANCE(caps)
		: IA32_HWP_CAPS_HIGHEST_PERFORMANCE(caps);
	if (maximum < minimum)
		maximum = minimum;
	hwpRequest &= ~IA32_HWP_REQUEST_MAXIMUM_PERFORMANCE;
	hwpRequest |= maximum << 8;

	if (sHWPEPP) {
		hwpRequest &= ~IA32_HWP_REQUEST_ENERGY_PERFORMANCE_PREFERENCE;
		hwpRequest |= (uint64)kHWPEPP[profile] << 24;
	} else if (x86_check_feature(IA32_FEATURE_EPB, FEATURE_6_ECX)) {
		// The bias is a hint: a CPU that refuses it keeps its own.
		uint64 perfBias;
		if (x86_read_msr_safe(IA32_MSR_ENERGY_PERF_BIAS, &perfBias)
				== B_OK) {
			perfBias &= ~(0xfULL << 0);
			perfBias |= (uint64)kEPB[profile] << 0;
			x86_write_msr_safe(IA32_MSR_ENERGY_PERF_BIAS, perfBias);
		}
	}

	status_t written;
	if (sHWPPackage) {
		written = x86_write_msr_safe(IA32_MSR_HWP_REQUEST, hwpRequest
			| IA32_HWP_REQUEST_PACKAGE_CONTROL);
		if (written == B_OK)
			written = x86_write_msr_safe(IA32_MSR_HWP_REQUEST_PKG, hwpRequest);
	} else
		written = x86_write_msr_safe(IA32_MSR_HWP_REQUEST, hwpRequest);
	if (written != B_OK) {
		atomic_add(&sMSRRefused, 1);
		return;
	}

	uint64 actual = 0;
	x86_read_msr_safe(IA32_MSR_HWP_REQUEST, &actual);
	entry->fHWPRequest = actual;
}


/*!	A profile or mode change: only IA32_HWP_REQUEST changes. */
static void
set_hwp_request(void* /* dummy */, int cpu)
{
	write_hwp_request(&sCPUEntries[cpu]);
}


/*!	Enables HWP on this CPU, once, at init: intel_pstate_hwp_enable() and
	intel_pstate_enable_hwp_interrupt() in Linux, in their order. The HWP
	notification interrupt stays off (Linux turns it on for its thermal
	interrupt handler; R5 has none and keeps the thermal LVT masked, see
	apic.cpp). The Intel SDM allows the other HWP registers only once HWP
	is on. A CPU that refuses one of them leaves this CPU as it is;
	init_pstates() then does not load the module.
*/
static void
enable_hwp(void* /* dummy */, int cpu)
{
	CPUEntry* entry = &sCPUEntries[cpu];
	bool notify = x86_check_feature(IA32_FEATURE_HWP_NOTIFY, FEATURE_6_EAX);

	x86_read_msr_safe(IA32_MSR_PM_ENABLE, &entry->fPMEnableBefore);

	if (notify && x86_write_msr_safe(IA32_MSR_HWP_INTERRUPT, 0) != B_OK) {
		atomic_add(&sMSRRefused, 1);
		return;
	}
	if (x86_write_msr_safe(IA32_MSR_PM_ENABLE, 1) != B_OK) {
		atomic_add(&sMSRRefused, 1);
		return;
	}
	if (notify) {
		x86_read_msr_safe(IA32_MSR_HWP_STATUS, &entry->fHWPStatusBefore);
		if (x86_write_msr_safe(IA32_MSR_HWP_STATUS, 0) != B_OK) {
			atomic_add(&sMSRRefused, 1);
			return;
		}
	}

	if (x86_read_msr_safe(IA32_MSR_HWP_CAPABILITIES, &entry->fHWPCaps) != B_OK
		|| x86_read_msr_safe(IA32_MSR_HWP_REQUEST, &entry->fHWPRequestBefore)
			!= B_OK) {
		atomic_add(&sMSRRefused, 1);
		return;
	}

	write_hwp_request(entry);
}


/*!	One line per CPU with the full 64-bit values, from thread context. */
static void
log_hwp(const char* what)
{
	int32 profile = atomic_get(&sProfile);
	for (int32 cpu = 0; cpu < smp_get_num_cpus(); cpu++) {
		CPUEntry* entry = &sCPUEntries[cpu];
		uint64 request = entry->fHWPRequest;
		dprintf("R5 HWP %s: cpu %" B_PRId32 " profile %" B_PRId32 " caps "
			"0x%016" B_PRIx64 " request 0x%016" B_PRIx64 " (was 0x%016"
			B_PRIx64 ") pm_enable was 0x%" B_PRIx64 " hwp_status was 0x%"
			B_PRIx64 " epp %" B_PRIu64 " min %" B_PRIu64 " max %" B_PRIu64
			"\n", what, cpu, profile, entry->fHWPCaps, request,
			entry->fHWPRequestBefore, entry->fPMEnableBefore,
			entry->fHWPStatusBefore, (request >> 24) & 0xff, request & 0xff,
			(request >> 8) & 0xff);
	}
}


/*!	The thermal and HWP status of this CPU, for the 10 s log. Interrupts
	are off: only reads.
*/
static void
read_thermal_status(void* /* dummy */, int cpu)
{
	CPUEntry* entry = &sCPUEntries[cpu];
	x86_read_msr_safe(kMSRThermStatus, &entry->fThermStatus);
	if (x86_check_feature(IA32_FEATURE_PTM, FEATURE_6_EAX)) {
		x86_read_msr_safe(kMSRPackageThermStatus,
			&entry->fPackageThermStatus);
	}
	if (sHWPActive) {
		x86_read_msr_safe(IA32_MSR_HWP_STATUS, &entry->fHWPStatus);
		x86_read_msr_safe(IA32_MSR_HWP_REQUEST, &entry->fHWPRequest);
	}
}


static int32
temperature(uint64 status)
{
	// bits 22:16 count down from TjMax, valid with bit 31
	if (sTjMax <= 0 || (status & kThermReadingValid) == 0)
		return -1;
	return sTjMax - (int32)((status >> 16) & 0x7f);
}


/*!	Every 10 s while "r5_thermal_stats true" is set (#5614): the thermal
	status of the package and of every core, IA32_HWP_STATUS and the
	current IA32_HWP_REQUEST, so a freeze under load leaves the last
	values in the log.
*/
static status_t
thermal_stats_thread(void* /* data */)
{
	while (acquire_sem_etc(sThermalStatsSem, 1, B_RELATIVE_TIMEOUT,
			10000000) == B_TIMED_OUT) {
		call_all_cpus_sync(read_thermal_status, NULL);

		uint64 package = sCPUEntries[0].fPackageThermStatus;
		dprintf("R5 thermal: package 0x%016" B_PRIx64 " (%" B_PRId32 " C), "
			"tjmax %" B_PRId32 " C\n", package, temperature(package),
			sTjMax);
		for (int32 cpu = 0; cpu < smp_get_num_cpus(); cpu++) {
			CPUEntry* entry = &sCPUEntries[cpu];
			dprintf("R5 thermal: cpu %" B_PRId32 " therm 0x%016" B_PRIx64
				" (%" B_PRId32 " C) hwp_status 0x%016" B_PRIx64 " request "
				"0x%016" B_PRIx64 "\n", cpu, entry->fThermStatus,
				temperature(entry->fThermStatus), entry->fHWPStatus,
				entry->fHWPRequest);
		}
	}
	return B_OK;
}


static void
start_thermal_stats()
{
	uint64 target;
	if (x86_read_msr_safe(kMSRTemperatureTarget, &target) == B_OK)
		sTjMax = (target >> 16) & 0xff;

	sThermalStatsSem = create_sem(0, "intel_pstates thermal stats");
	if (sThermalStatsSem < 0)
		return;
	sThermalStatsThread = spawn_kernel_thread(thermal_stats_thread,
		"intel_pstates thermal stats", B_LOW_PRIORITY, NULL);
	if (sThermalStatsThread < 0) {
		delete_sem(sThermalStatsSem);
		sThermalStatsSem = -1;
		return;
	}
	resume_thread(sThermalStatsThread);
	dprintf("R5 thermal: status every 10 s (r5_thermal_stats)\n");
}


static void
stop_thermal_stats()
{
	if (sThermalStatsThread < 0)
		return;
	delete_sem(sThermalStatsSem);
	sThermalStatsSem = -1;
	status_t result;
	wait_for_thread(sThermalStatsThread, &result);
	sThermalStatsThread = -1;
}
// SPDX-SnippetEnd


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

	// #5614: the kernel settings (Linux: intel_pstate=no_hwp)
	bool noHWP = false;
	void* settings = load_driver_settings("kernel");
	if (settings != NULL) {
		noHWP = get_driver_boolean_parameter(settings, "r5_intel_no_hwp",
			false, false);
		sThermalStats = get_driver_boolean_parameter(settings,
			"r5_thermal_stats", false, false);
		unload_driver_settings(settings);
	}

	// turbo_is_disabled()
	uint64 miscEnable = 0;
	x86_read_msr_safe(kMSRMiscEnable, &miscEnable);
	sTurboDisabled = (miscEnable & kMiscEnableTurboDisable) != 0;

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
		// #5614: firmware that left HWP off and was not told that the OS
		// handles it (the ACPI processor handshake, r5_acpi_processor.cpp)
		// may hang in SMM once HWP is on, so HWP stays off then. Firmware
		// without the methods to tell it cannot wait for that (#5637).
		int32 handshake = r5_acpi_processor_result(NULL);
		bool told = handshake == R5_ACPI_PROCESSOR_OSC
			|| handshake == R5_ACPI_PROCESSOR_PDC
			|| handshake == R5_ACPI_PROCESSOR_NO_METHODS;
		sHWPActive = forced || ((sHWPEPP || dec) && !noHWP && told);
		if (forced) {
			dprintf("intel_pstates: HWP enabled by the firmware%s\n",
				noHWP ? ", r5_intel_no_hwp has no effect" : "");
		} else if (noHWP)
			dprintf("intel_pstates: HWP not enabled (r5_intel_no_hwp)\n");
		else if (!told) {
			dprintf("intel_pstates: HWP not enabled: the ACPI processor "
				"handshake did not reach every processor (result %" B_PRId32
				")\n", handshake);
		}
	}
	sMinPState = (platformInfo >> 40) & 0xff;
	sMaxPState = (platformInfo >> 8) & 0xff;
	uint64 turboRatio = 0;
	x86_read_msr_safe(IA32_MSR_TURBO_RATIO_LIMIT, &turboRatio);
	sBoostPState = max_c(turboRatio & 0xff, sMaxPState);
	if (sTurboDisabled) {
		dprintf("intel_pstates: turbo disabled by the firmware "
			"(IA32_MISC_ENABLE 0x%016" B_PRIx64 ")\n", miscEnable);
		sBoostPState = sMaxPState;
	}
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

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// #5614: the low latency mode without a call to the CPUs, then HWP is
	// enabled once per CPU (intel_pstate_init_cpu() in Linux), which also
	// writes the first request. Before, the mode change and the init both
	// enabled HWP again on every CPU.
	sAvoidBoost = false;
	atomic_set(&sProfile, R5_POWER_PROFILE_PERFORMANCE);
	if (sHWPActive)
		call_all_cpus_sync(enable_hwp, NULL);
	else
		call_all_cpus_sync(set_normal_pstate, NULL);
	if (atomic_get(&sMSRRefused) != 0) {
		dprintf("intel_pstates: a CPU refused a P-state MSR, not used\n");
		delete[] sCPUEntries;
		sCPUEntries = NULL;
		return B_ERROR;
	}
	if (sHWPActive)
		log_hwp("enabled");
	if (sThermalStats)
		start_thermal_stats();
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
	int32 refused = atomic_get(&sMSRRefused);
	// Without HWP the scheduler moves the P-state between the minimum and
	// the boost; Power saver keeps it below the boost.
	sAvoidBoost = profile == R5_POWER_PROFILE_SAVER;
	// #5614: with HWP only IA32_HWP_REQUEST changes, and the values are
	// logged here, not from the CPUs with interrupts off.
	if (sHWPActive) {
		call_all_cpus_sync(set_hwp_request, NULL);
		log_hwp("profile");
	} else
		call_all_cpus_sync(set_normal_pstate, NULL);
	if (atomic_get(&sMSRRefused) != refused)
		return B_ERROR;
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
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// HWP cannot be turned off again once it is on (Intel SDM): only the
	// P-state path goes back to the maximum.
	stop_thermal_stats();
	if (!sHWPActive)
		call_all_cpus_sync(set_normal_pstate, NULL);
	// SPDX-SnippetEnd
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

