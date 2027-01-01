/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	The processors, for r5_layer_haiku.h. */


#include <ACPI.h>
#include <KernelExport.h>

#include <boot/kernel_args.h>
#include <cpu.h>
#include <smp.h>
#include <thread.h>
#include <util/Random.h>
#include <arch/x86/arch_cpu.h>
#include <arch/x86/arch_system_info.h>
#include <arch/x86/timer.h>

#include <r5_layer_haiku.h>


static const uint64 kStackPattern = 0x5a5a5a5a5a5a5a5a;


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
	info->amd = cpu.vendor == VENDOR_AMD;
	info->family = cpu.family + cpu.extended_family;
	info->model = cpu.extended_model << 4 | cpu.model;

	info->cores = 0;
	for (int32 i = 0; i < smp_get_num_cpus(); i++) {
		const int* id = gCPU[i].topology_id;
		if (id[CPU_TOPOLOGY_SMT] == 0
			&& id[CPU_TOPOLOGY_PACKAGE]
				== gCPU[0].topology_id[CPU_TOPOLOGY_PACKAGE]) {
			info->cores++;
		}
	}

	// in pieces of eight bytes (Intel's manual, volume 2A, CPUID leaf 1)
	cpuid_info leaf;
	get_current_cpuid(&leaf, 1, 0);
	info->flush_line = (leaf.regs.ebx >> 8 & 0xff) * 8;
	info->tsc_khz = gCPUClockSpeed / 1000;
}


/*!	The module stays in use, because the table is its memory. Without ACPI there
	is no module. */
const void*
lx_haiku_acpi_table(const char* name, unsigned int number)
{
	acpi_module_info* acpi;
	if (get_module(B_ACPI_MODULE_NAME,
			reinterpret_cast<module_info**>(&acpi)) != B_OK) {
		return NULL;
	}

	void* table = NULL;
	if (acpi->get_table(name, number, &table) == B_OK && table != NULL)
		return table;
	put_module(B_ACPI_MODULE_NAME);
	return NULL;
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


static uint64*
stack_start()
{
	return reinterpret_cast<uint64*>(thread_get_current_thread()
		->kernel_stack_base + KERNEL_STACK_GUARD_PAGES * B_PAGE_SIZE);
}


/*!	Leaves the last bytes above its own frame alone. An interrupt may use the
	same place meanwhile, but is gone again before this goes on.
*/
void __attribute__((noinline))
lx_haiku_stack_fill()
{
	const addr_t here = reinterpret_cast<addr_t>(__builtin_frame_address(0));
	volatile uint64* const end
		= reinterpret_cast<uint64*>(ROUNDDOWN(here - 256, sizeof(uint64)));
	for (volatile uint64* word = stack_start(); word < end; word++)
		*word = kStackPattern;
}


unsigned long
lx_haiku_stack_untouched()
{
	const addr_t here = reinterpret_cast<addr_t>(__builtin_frame_address(0));
	const uint64* const start = stack_start();
	const uint64* word = start;
	while (reinterpret_cast<addr_t>(word) < here && *word == kStackPattern)
		word++;
	return (word - start) * sizeof(uint64);
}
