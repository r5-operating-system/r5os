/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Read-only snapshot of AMD hardware P-states and Intel HWP.
 * This file is linked into the kernel, so it stays MIT.
 * It does not write an MSR.
 *
 * Every MSR read here goes through x86_read_msr_safe() (issue #5259): a
 * report that only exists for diagnosis must never stop a boot. A CPU that
 * refuses a register shows "not readable" for it.
 */


#include "r5_pstate.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <Drivers.h>

#include <cpu.h>
#include <debug.h>
#include <smp.h>
#include <thread.h>

#include <fs/devfs.h>
#include <util/AutoLock.h>

#include <arch/x86/apic.h>
#include <arch/x86/arch_cpu.h>
#include <arch/x86/r5_msr.h>
#include <arch/x86/timer.h>
#include <r5_pstate_info.h>
#include <arch/vm.h>
#ifdef __x86_64__
#include "paging/64bit/X86PagingMethod64Bit.h"
#endif


static const uint32 kAmdPStateLimit = 0xc0010061;
static const uint32 kAmdPStateStatus = 0xc0010063;
static const size_t kReportBytes = 4096;


static void
append(char* buffer, size_t capacity, size_t* used, const char* format, ...)
{
	if (*used >= capacity)
		return;

	va_list args;
	va_start(args, format);
	int wrote = vsnprintf(buffer + *used, capacity - *used, format, args);
	va_end(args);
	if (wrote < 0)
		return;
	if (size_t(wrote) >= capacity - *used)
		*used = capacity - 1;
	else
		*used += size_t(wrote);
}


// Reads one MSR for the report. Returns false, and adds a "not readable"
// line, when the CPU refused it.
static bool
read_msr(char* buffer, size_t capacity, size_t* used, const char* name,
	uint32 msr, uint64* value)
{
	if (x86_read_msr_safe(msr, value) == B_OK)
		return true;

	append(buffer, capacity, used, "R5 CPU: %s (msr 0x%" B_PRIx32
		") not readable\n", name, msr);
	return false;
}


static bool
zen_pstate_mhz(uint64 value, uint32* mhz)
{
	uint32 denominator = uint32((value >> 8) & 0x3f);
	uint32 numerator = uint32(value & 0xff);
	if (denominator < 0x8 || denominator > 0x2c)
		return false;
	if (denominator > 0x1a && (denominator % 2) == 1)
		return false;
	if (numerator < 0x10)
		return false;

	*mhz = 200 * numerator / denominator;
	return true;
}


static void
append_amd(char* buffer, size_t capacity, size_t* used, uint32 family)
{
	bool hardware = x86_check_feature(IA32_FEATURE_AMD_HW_PSTATE,
		FEATURE_EXT_7_EDX);
	bool cppc = x86_check_feature(IA32_FEATURE_CPPC, FEATURE_EXT_8_EBX);
	append(buffer, capacity, used, "R5 CPU: amd_hw_pstate %u cppc %u\n",
		hardware ? 1u : 0u, cppc ? 1u : 0u);
	if (!hardware && !cppc)
		return;

	uint64 limit = 0;
	uint64 status = 0;
	if (hardware
		&& read_msr(buffer, capacity, used, "pstate_limit", kAmdPStateLimit,
			&limit)
		&& read_msr(buffer, capacity, used, "pstate_status",
			kAmdPStateStatus, &status)) {
		uint32 current = uint32(status & 0x7);
		append(buffer, capacity, used,
			"R5 CPU: pstate_limit 0x%" B_PRIx64
			" pstate_status 0x%" B_PRIx64 " current %" B_PRIu32 "\n",
			limit, status, current);

		bool zen = family == 0x17 || family == 0x19;
		for (uint32 index = 0; index < 8; index++) {
			uint64 defined = 0;
			if (!read_msr(buffer, capacity, used, "pstate_def",
					MSR_F10H_PSTATEDEF(index), &defined)) {
				break;
			}
			if ((defined & PSTATEDEF_EN) == 0) {
				append(buffer, capacity, used,
					"R5 CPU: pstate %" B_PRIu32 " disabled raw 0x%"
					B_PRIx64 "\n", index, defined);
				break;
			}

			uint32 fid = uint32(defined & 0xff);
			uint32 did = uint32((defined >> 8) & 0x3f);
			uint32 mhz = 0;
			const char* mark = index == current ? " current" : "";
			if (zen && zen_pstate_mhz(defined, &mhz)) {
				append(buffer, capacity, used,
					"R5 CPU: pstate %" B_PRIu32 " fid %" B_PRIu32
					" did %" B_PRIu32 " mhz %" B_PRIu32
					" raw 0x%" B_PRIx64 "%s\n",
					index, fid, did, mhz, defined, mark);
			} else {
				append(buffer, capacity, used,
					"R5 CPU: pstate %" B_PRIu32 " fid %" B_PRIu32
					" did %" B_PRIu32 " mhz n/a raw 0x%" B_PRIx64 "%s\n",
					index, fid, did, defined, mark);
			}
		}
	}

	uint64 cap = 0;
	uint64 enable = 0;
	uint64 request = 0;
	uint64 cppcStatus = 0;
	if (cppc
		&& read_msr(buffer, capacity, used, "cppc_cap", MSR_AMD_CPPC_CAP1,
			&cap)
		&& read_msr(buffer, capacity, used, "cppc_enable",
			MSR_AMD_CPPC_ENABLE, &enable)
		&& read_msr(buffer, capacity, used, "cppc_request", MSR_AMD_CPPC_REQ,
			&request)
		&& read_msr(buffer, capacity, used, "cppc_status",
			MSR_AMD_CPPC_STATUS, &cppcStatus)) {
		append(buffer, capacity, used,
			"R5 CPU: cppc_cap 0x%" B_PRIx64 " lowest %u low_nonlinear %u"
			" nominal %u highest %u\n",
			cap,
			unsigned(AMD_CPPC_LOWEST_PERF(cap)),
			unsigned(AMD_CPPC_LOWNONLIN_PERF(cap)),
			unsigned(AMD_CPPC_NOMINAL_PERF(cap)),
			unsigned(AMD_CPPC_HIGHEST_PERF(cap)));
		append(buffer, capacity, used,
			"R5 CPU: cppc_enable 0x%" B_PRIx64 " request 0x%" B_PRIx64
			" status 0x%" B_PRIx64 "\n",
			enable, request, cppcStatus);
		append(buffer, capacity, used,
			"R5 CPU: cppc_request max %u min %u desired %u epp %u\n",
			unsigned(request & 0xff),
			unsigned((request >> 8) & 0xff),
			unsigned((request >> 16) & 0xff),
			unsigned((request >> 24) & 0xff));
	}
}


static void
append_intel(char* buffer, size_t capacity, size_t* used)
{
	bool hwp = x86_check_feature(IA32_FEATURE_HWP, FEATURE_6_EAX);
	append(buffer, capacity, used, "R5 CPU: hwp %u\n", hwp ? 1u : 0u);
	if (!hwp)
		return;

	// IA32_PM_ENABLE first, as Linux does (intel_pstate.c,
	// intel_pstate_hwp_is_enabled()). The Intel SDM (vol. 3B, "Enabling
	// HWP") allows the other HWP registers only after HWP is enabled, so
	// IA32_HWP_CAPABILITIES and IA32_HWP_REQUEST give a #GP before that.
	// Linux reads them only after it wrote IA32_PM_ENABLE itself
	// (intel_pstate_hwp_enable()) or found it set. Until the intel_pstates
	// module enables HWP, this report only says so. Issue #5259: reading
	// IA32_HWP_CAPABILITIES first stopped the boot on a 12th-gen Intel
	// laptop, most likely one whose firmware leaves HWP off.
	uint64 enable = 0;
	if (!read_msr(buffer, capacity, used, "hwp_enable", IA32_MSR_PM_ENABLE,
			&enable)) {
		return;
	}
	append(buffer, capacity, used,
		"R5 CPU: hwp_enable 0x%" B_PRIx64 "\n", enable);
	if ((enable & 1) == 0) {
		append(buffer, capacity, used,
			"R5 CPU: hwp off, hwp_caps and hwp_request not read\n");
		return;
	}

	uint64 caps = 0;
	if (read_msr(buffer, capacity, used, "hwp_caps",
			IA32_MSR_HWP_CAPABILITIES, &caps)) {
		append(buffer, capacity, used,
			"R5 CPU: hwp_caps 0x%" B_PRIx64 " highest %u guaranteed %u"
			" efficient %u lowest %u\n",
			caps,
			unsigned(IA32_HWP_CAPS_HIGHEST_PERFORMANCE(caps)),
			unsigned(IA32_HWP_CAPS_GUARANTEED_PERFORMANCE(caps)),
			unsigned(IA32_HWP_CAPS_EFFICIENT_PERFORMANCE(caps)),
			unsigned(IA32_HWP_CAPS_LOWEST_PERFORMANCE(caps)));
	}

	uint64 request = 0;
	if (read_msr(buffer, capacity, used, "hwp_request", IA32_MSR_HWP_REQUEST,
			&request)) {
		append(buffer, capacity, used,
			"R5 CPU: hwp_request 0x%" B_PRIx64 "\n", request);
	}
}


static size_t
format_report(char* buffer, size_t capacity)
{
	size_t used = 0;
	if (capacity == 0)
		return 0;
	buffer[0] = '\0';

	// Pin to the current CPU so the CPU number and every per-CPU MSR in the
	// snapshot come from the same logical processor.
	Thread* thread = thread_get_current_thread();
	if (thread != NULL)
		thread_pin_to_current_cpu(thread);

	cpu_ent* cpu = get_cpu_struct();
	const char* vendor = "other";
	if (cpu->arch.vendor == VENDOR_AMD)
		vendor = "amd";
	else if (cpu->arch.vendor == VENDOR_HYGON)
		vendor = "hygon";
	else if (cpu->arch.vendor == VENDOR_INTEL)
		vendor = "intel";

	uint32 family = uint32(cpu->arch.family + cpu->arch.extended_family);
	uint32 model = uint32((cpu->arch.extended_model << 4) | cpu->arch.model);
	append(buffer, capacity, &used,
		"R5 CPU: cpu %" B_PRId32 " vendor %s family 0x%" B_PRIx32
		" model 0x%" B_PRIx32 " name %s\n",
		smp_get_current_cpu(), vendor, family, model, cpu->arch.model_name);
	append(buffer, capacity, &used,
		"R5 CPU: tsc_hz %" B_PRId64 "\n", gCPUClockSpeed);

	if (x86_check_feature(IA32_FEATURE_EXT_HYPERVISOR, FEATURE_EXT)) {
		append(buffer, capacity, &used,
			"R5 CPU: hypervisor bit set, hardware MSRs not read\n");
		append(buffer, capacity, &used, "R5 CPU: no msr write\n");
		if (thread != NULL)
			thread_unpin_from_current_cpu(thread);
		return used;
	}

	if (cpu->arch.vendor == VENDOR_AMD || cpu->arch.vendor == VENDOR_HYGON)
		append_amd(buffer, capacity, &used, family);
	else if (cpu->arch.vendor == VENDOR_INTEL)
		append_intel(buffer, capacity, &used);
	else {
		append(buffer, capacity, &used,
			"R5 CPU: no AMD hardware P-state and no Intel HWP on this cpu\n");
	}

	if (x86_check_feature(IA32_FEATURE_APERFMPERF, FEATURE_6_ECX)) {
		uint64 mperf = 0;
		uint64 aperf = 0;
		if (read_msr(buffer, capacity, &used, "mperf", IA32_MSR_MPERF,
				&mperf)
			&& read_msr(buffer, capacity, &used, "aperf", IA32_MSR_APERF,
				&aperf)) {
			append(buffer, capacity, &used,
				"R5 CPU: mperf 0x%" B_PRIx64 " aperf 0x%" B_PRIx64 "\n",
				mperf, aperf);
		}
	}

	if (thread != NULL)
		thread_unpin_from_current_cpu(thread);

	append(buffer, capacity, &used, "R5 CPU: no msr write\n");
	return used;
}


static void
print_lines(const char* text)
{
	const char* cursor = text;
	while (cursor != NULL && cursor[0] != '\0') {
		const char* end = strchr(cursor, '\n');
		size_t length = end != NULL ? size_t(end - cursor) : strlen(cursor);
		char line[192];
		if (length >= sizeof(line))
			length = sizeof(line) - 1;
		memcpy(line, cursor, length);
		line[length] = '\0';
		dprintf("%s\n", line);
		if (end == NULL)
			break;
		cursor = end + 1;
	}
}


struct r5_pstate_cookie {
	char*	text;
	size_t	length;
};


extern "C" {


static status_t
r5_pstate_open(const char* name, uint32 flags, void** _cookie)
{
	(void)name;
	(void)flags;

	r5_pstate_cookie* cookie = static_cast<r5_pstate_cookie*>(
		malloc(sizeof(r5_pstate_cookie)));
	if (cookie == NULL)
		return B_NO_MEMORY;
	cookie->text = static_cast<char*>(malloc(kReportBytes));
	if (cookie->text == NULL) {
		free(cookie);
		return B_NO_MEMORY;
	}
	cookie->length = format_report(cookie->text, kReportBytes);
	*_cookie = cookie;
	return B_OK;
}


static status_t
r5_pstate_close(void* cookie)
{
	(void)cookie;
	return B_OK;
}


static status_t
r5_pstate_free(void* _cookie)
{
	r5_pstate_cookie* cookie = static_cast<r5_pstate_cookie*>(_cookie);
	if (cookie != NULL) {
		free(cookie->text);
		free(cookie);
	}
	return B_OK;
}


extern bool gHasXsave;
extern bool gHasXsavec;
extern "C" bool r5_apic_timer_uses_tsc_deadline(void);
extern "C" bool r5_cpu_idle_has_module(void);


static inline uint64
read_xcr0()
{
	uint32 lo, hi;
	__asm__ __volatile__("xgetbv" : "=a"(lo), "=d"(hi) : "c"(0));
	return (uint64(hi) << 32) | lo;
}


static status_t
r5_pstate_control(void* cookie, uint32 op, void* data, size_t length)
{
	(void)cookie;
	if (op == R5_PSTATE_WC_DIRECT_MAP) {
		// The node is readable by everyone (CPU report, installer audit C1);
		// the self-test changes the kernel's direct map, so only root.
		if (geteuid() != 0)
			return B_NOT_ALLOWED;
		return r5_wc_direct_map_selftest(48);
	}
	if (op == R5_PSTATE_MSR_FAULT_TEST) {
		// Issue #5259: shows that a refused MSR comes back as an error.
		// An AMD CPU refuses 0x771, so does an Intel CPU with HWP off, and
		// QEMU with KVM should too (KVM has no HWP). QEMU without KVM may
		// read 0 for an MSR it does not know.
		if (geteuid() != 0)
			return B_NOT_ALLOWED;
		if (data == NULL || length < sizeof(r5_pstate_msr_probe)
			|| !IS_USER_ADDRESS(data)) {
			return B_BAD_ADDRESS;
		}
		r5_pstate_msr_probe probe = {};
		probe.size = sizeof(probe);
		probe.msr = IA32_MSR_HWP_CAPABILITIES;
		uint64 value = 0;
		{
			// one CPU from the read to the CPU number
			InterruptsLocker locker;
			probe.status = x86_read_msr_safe(probe.msr, &value);
			probe.cpu = uint32(smp_get_current_cpu());
		}
		probe.value = value;
		dprintf("R5 CPU: msr fault test cpu %" B_PRIu32 " msr 0x%" B_PRIx32
			" %s value 0x%" B_PRIx64 "\n", probe.cpu, probe.msr,
			probe.status == B_OK ? "readable" : "refused, no panic",
			probe.value);
		return user_memcpy(data, &probe, sizeof(probe));
	}
	if (op != R5_PSTATE_GET_KERNEL_INFO)
		return B_BAD_VALUE;
	if (data == NULL || length < sizeof(r5_pstate_kernel_info)
		|| !IS_USER_ADDRESS(data)) {
		return B_BAD_ADDRESS;
	}

	r5_pstate_kernel_info info = {};
	info.size = sizeof(info);

	uint64 cr4 = x86_read_cr4();
	if ((cr4 & IA32_CR4_SMEP) != 0)
		info.flags |= R5_KERNEL_F_SMEP;
	if ((cr4 & IA32_CR4_SMAP) != 0)
		info.flags |= R5_KERNEL_F_SMAP;
	if ((cr4 & (1ULL << 17)) != 0)
		info.flags |= R5_KERNEL_F_PCID;
	if (x86_check_feature(IA32_FEATURE_AMD_EXT_NX, FEATURE_EXT_AMD))
		info.flags |= R5_KERNEL_F_NX;
	if (x86_check_feature(IA32_FEATURE_PAT, FEATURE_COMMON))
		info.flags |= R5_KERNEL_F_PAT;
	if (x2apic_available())
		info.flags |= R5_KERNEL_F_X2APIC;
	if (x86_check_feature(IA32_FEATURE_INVPCID, FEATURE_7_EBX))
		info.flags |= R5_KERNEL_F_INVPCID;
	if (x86_check_feature(IA32_FEATURE_CLFLUSHOPT, FEATURE_7_EBX))
		info.flags |= R5_KERNEL_F_CLFLUSHOPT;
#ifdef __x86_64__
	if (X86PagingMethod64Bit::LargePagesEnabled())
		info.flags |= R5_KERNEL_F_LARGE_PAGES;
#endif
	if (x86_check_feature(IA32_FEATURE_CPPC, FEATURE_EXT_8_EBX))
		info.flags |= R5_KERNEL_F_CPPC;
	if (x86_check_feature(IA32_FEATURE_HWP, FEATURE_6_EAX))
		info.flags |= R5_KERNEL_F_HWP;
	if (r5_apic_timer_uses_tsc_deadline())
		info.flags |= R5_KERNEL_F_TSC_DEADLINE;
	if (r5_cpu_idle_has_module()
		&& x86_check_feature(IA32_FEATURE_EXT_MONITOR, FEATURE_EXT))
		info.flags |= R5_KERNEL_F_MWAIT_IDLE;
#if KDEBUG_LEVEL > 0
	info.flags |= R5_KERNEL_F_DEBUG;
#endif

	if (gHasXsavec)
		info.xsave_variant = R5_XSAVE_XSAVEC;
	else if (gHasXsave)
		info.xsave_variant = R5_XSAVE_XSAVE;
	else
		info.xsave_variant = R5_XSAVE_FXSAVE;

	if ((cr4 & IA32_CR4_OSXSAVE) != 0)
		info.xcr0 = read_xcr0();

	return user_memcpy(data, &info, sizeof(info));
}


static status_t
r5_pstate_read(void* _cookie, off_t position, void* buffer, size_t* numBytes)
{
	r5_pstate_cookie* cookie = static_cast<r5_pstate_cookie*>(_cookie);
	if (cookie == NULL || position < 0
		|| uint64(position) >= cookie->length) {
		*numBytes = 0;
		return B_OK;
	}

	size_t left = cookie->length - size_t(position);
	if (*numBytes > left)
		*numBytes = left;
	// The buffer is the caller's. memcpy touches it with SMAP still
	// active and panics on hardware. QEMU's CPU did not.
	status_t copied = user_memcpy(buffer, cookie->text + position, *numBytes);
	if (copied != B_OK) {
		*numBytes = 0;
		return copied;
	}
	return B_OK;
}


static status_t
r5_pstate_write(void* cookie, off_t position, const void* buffer,
	size_t* numBytes)
{
	(void)cookie;
	(void)position;
	(void)buffer;
	*numBytes = 0;
	return B_NOT_ALLOWED;
}


}


static device_hooks sPstateHooks = {
	r5_pstate_open,
	r5_pstate_close,
	r5_pstate_free,
	r5_pstate_control,
	r5_pstate_read,
	r5_pstate_write,
	NULL,
	NULL,
	NULL,
	NULL
};


void
r5_pstate_publish()
{
	char buffer[kReportBytes];
	format_report(buffer, sizeof(buffer));
	print_lines(buffer);

	status_t status = devfs_publish_device("misc/r5_pstate", &sPstateHooks);
	dprintf("R5 CPU: publish misc/r5_pstate status %" B_PRId32 "\n", status);
}
