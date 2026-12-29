/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	The processors, for r5_layer_haiku.h. */


#include <KernelExport.h>

#include <boot/kernel_args.h>
#include <cpu.h>
#include <smp.h>
#include <util/Random.h>
#include <arch/x86/arch_cpu.h>
#include <arch/x86/arch_system_info.h>
#include <arch/x86/timer.h>

#include <r5_layer_haiku.h>


struct Call {
	void	(*function)(void*);
	void*	data;
};


static void
call_function(void* _call, int cpu)
{
	const Call* call = static_cast<const Call*>(_call);
	call->function(call->data);
}


static void
flush_caches(void* cookie, int cpu)
{
	asm volatile("wbinvd" : : : "memory");
}


void
lx_haiku_cpu_info(struct lx_haiku_cpu_info* info)
{
	static const struct {
		uint32				bit;
		x86_feature_type	type;
		unsigned int		feature;
	} kFeatures[] = {
		{ IA32_FEATURE_CLFSH, FEATURE_COMMON, LX_HAIKU_CPU_CLFLUSH },
		{ IA32_FEATURE_CLFLUSHOPT, FEATURE_7_EBX, LX_HAIKU_CPU_CLFLUSHOPT },
		{ IA32_FEATURE_EXT_SSE4_1, FEATURE_EXT, LX_HAIKU_CPU_SSE4_1 },
		{ static_cast<uint32>(IA32_FEATURE_EXT_HYPERVISOR), FEATURE_EXT,
			LX_HAIKU_CPU_HYPERVISOR }
	};

	info->features = 0;
	for (size_t i = 0; i < B_COUNT_OF(kFeatures); i++) {
		if (x86_check_feature(kFeatures[i].bit, kFeatures[i].type))
			info->features |= kFeatures[i].feature;
	}

	const arch_cpu_info& cpu = gCPU[0].arch;
	info->intel = cpu.vendor == VENDOR_INTEL;
	info->family = cpu.family + cpu.extended_family;
	info->model = cpu.extended_model << 4 | cpu.model;

	// in pieces of eight bytes (Intel's manual, volume 2A, CPUID leaf 1)
	cpuid_info leaf;
	get_current_cpuid(&leaf, 1, 0);
	info->flush_line = (leaf.regs.ebx >> 8 & 0xff) * 8;
	info->tsc_khz = gCPUClockSpeed / 1000;
}


/*!	The kernel's own takes no lock and does not wait. */
unsigned long long
lx_haiku_random()
{
	return secure_get_random<uint64>();
}


int
lx_haiku_cpu()
{
	return smp_get_current_cpu();
}


void
lx_haiku_on_each_cpu(void (*function)(void*), void* data)
{
	Call call = { function, data };
	call_all_cpus_sync(&call_function, &call);
}


void
lx_haiku_flush_caches()
{
	call_all_cpus_sync(&flush_caches, NULL);
}
