/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What a driver asks of the processors: what they can do, which one this is,
 * work on all of them, and calculating with SSE in the kernel (linux/smp.h,
 * stop_machine.h, pm_qos.h, cpufreq.h, jump_label.h and x86's cpufeature.h,
 * cpu_device_id.h, fpu/api.h, tsc.h). For x86_64 only.
 */
#ifndef R5_MACHINE_H
#define R5_MACHINE_H


#include <r5_layer_haiku.h>


/* #pragma mark - what they can do */

#define X86_FEATURE_CLFLUSH		LX_HAIKU_CPU_CLFLUSH
#define X86_FEATURE_XMM4_1		LX_HAIKU_CPU_SSE4_1
#define X86_FEATURE_HYPERVISOR		LX_HAIKU_CPU_HYPERVISOR
#define X86_FEATURE_CLFLUSHOPT		LX_HAIKU_CPU_CLFLUSHOPT

/* lx_memory_init() calls it, and it asks Haiku's kernel once */
void lx_machine_init(void);
extern struct lx_haiku_cpu_info lx_cpu_info;
#define lx_cpu_has(feature)		((lx_cpu_info.features & (feature)) != 0)
#define boot_cpu_has(feature)		lx_cpu_has(feature)
#define static_cpu_has(feature)		lx_cpu_has(feature)
#define cpu_feature_enabled(feature)	lx_cpu_has(feature)

struct cpuinfo_x86 {
	/* X86_VENDOR_*, or 0 for another maker */
	u8 x86_vendor;
	/* the family; every x86_64 processor has 6 or more */
	u8 x86;
	u8 x86_model;
	/* how many bytes one clflush covers */
	u16 x86_clflush_size;
};
extern struct cpuinfo_x86 boot_cpu_data;
unsigned int topology_num_cores_per_package(void);
/* one computer does not mix models that a driver has to tell apart */
#define cpu_data(number)	boot_cpu_data

/* every x86_64 processor has this table of types of memory, and Haiku uses it */
#define pat_enabled()		true

/* whether something runs around this system */
#define X86_HYPER_NATIVE	0
/* which one is not known; it is never one of these */
#define X86_HYPER_MS_HYPERV	2
#define hypervisor_is_type(type) \
	((type) == X86_HYPER_NATIVE && !lx_cpu_has(X86_FEATURE_HYPERVISOR))

#define X86_VENDOR_INTEL	1
#define X86_VENDOR_AMD		2
#define X86_FAMILY_ANY		0
#define X86_MODEL_ANY		0xffff
struct x86_cpu_id {
	/* 0 ends the list */
	u16 vendor;
	u16 family;
	u16 model;
	kernel_ulong_t driver_data;
};
#define X86_MATCH_VENDOR_FAM_MODEL(maker, number, which, data) \
	{ .vendor = X86_VENDOR_##maker, .family = (number), .model = (which), \
		.driver_data = (kernel_ulong_t)(data) }
#define X86_MATCH_VENDOR_FAM(maker, number, data) \
	X86_MATCH_VENDOR_FAM_MODEL(maker, number, X86_MODEL_ANY, data)
/*	Intel's processors of family 6 by their model; the names are in
	asm/cpu_device_id.h, because i915 has cards with the same ones. */
#define X86_MATCH_VFM(number, data) \
	X86_MATCH_VENDOR_FAM_MODEL(INTEL, 6, number, data)
/* the entry that this processor is, or NULL */
const struct x86_cpu_id* x86_match_cpu(const struct x86_cpu_id* list);

/* thousands of ticks of its counter in a second; the rated speed */
#define tsc_khz			(lx_cpu_info.tsc_khz)
/* Haiku does not tell a driver the highest speed; it takes the rated one */
struct cpufreq_policy {
	struct {
		unsigned int max_freq;
	} cpuinfo;
};
#define cpufreq_cpu_get(number) \
	((void)(number), (struct cpufreq_policy*)NULL)
#define cpufreq_cpu_put(policy)		((void)(policy))


/* #pragma mark - one line of the cache */

/*	Both write a line back and forget it. The second does not wait for the ones
	before it; an older processor has only the first. */
static __always_inline void
clflush(volatile void* address)
{
	asm volatile("clflush %0" : "+m" (*(volatile char*)address));
}


void clflushopt(volatile void* address);


/* #pragma mark - which one, and all of them */

/*	A thread here can move to another one at any time, also between get_cpu()
	and put_cpu(). So this is good for a guess, not for data of one processor. */
int smp_processor_id(void);
#define raw_smp_processor_id()	smp_processor_id()
#define get_cpu()		smp_processor_id()
#define put_cpu()		do { } while (0)

/*	Calls it on every processor and waits for all. It may not wait or take a
	lock, and the caller may not be an interrupt. */
void lx_on_each_cpu(void (*function)(void*), void* data);
#define on_each_cpu(function, data, wait) \
	((void)(wait), lx_on_each_cpu(function, data))
/* writes back and forgets everything in all caches */
void wbinvd_on_all_cpus(void);

/*	Linux lets nothing else run meanwhile. The layer cannot: its locks are
	mutexes, and a stopped thread may have one that "function" needs. It keeps
	only other calls of this out, and says so once in the log. i915 uses it on
	Broxton with an IOMMU, which must not start on this layer. */
int stop_machine(int (*function)(void*), void* data, const void* processors);


/* #pragma mark - calculating */

/*	Between these the thread has SSE and the x87 with the settings that a program
	starts with. An interrupt keeps all registers of who it interrupts; a system
	call does not, and has the settings of the program that called. They are put
	back at the end. Unlike on Linux it may wait in between: Haiku keeps the
	settings per thread. */
void kernel_fpu_begin(void);
void kernel_fpu_end(void);

/*	The same for AMD's screen code, which begins again within what it began. The
	names are those of its dc_fpu.h. */
void dc_fpu_begin(const char* function, const int line);
void dc_fpu_end(const char* function, const int line);
bool dc_is_fp_enabled(void);
void dc_assert_fp_enabled(void);


/* #pragma mark - choices that are made once */

/* Linux writes the choice in the code; here it is a variable */
struct static_key_false {
	bool lx_on;
};
#define DEFINE_STATIC_KEY_FALSE(name)	struct static_key_false name
#define DECLARE_STATIC_KEY_FALSE(name)	extern struct static_key_false name
#define static_branch_enable(key)	WRITE_ONCE((key)->lx_on, true)
#define static_branch_disable(key)	WRITE_ONCE((key)->lx_on, false)
#define static_branch_likely(key)	likely(READ_ONCE((key)->lx_on))
#define static_branch_unlikely(key)	unlikely(READ_ONCE((key)->lx_on))


/* #pragma mark - keeping a processor awake */

/*	Only for Valleyview (Bay Trail), whose processor may not sleep deeply while
	its power unit is asked something. Haiku has no such call for a driver, so
	that one must not start on this layer. */
struct pm_qos_request {
	int lx_unused;
};
#define PM_QOS_DEFAULT_VALUE	(-1)
#define cpu_latency_qos_add_request(request, value) \
	((void)(request), (void)(value))
#define cpu_latency_qos_update_request(request, value) \
	((void)(request), (void)(value))
#define cpu_latency_qos_remove_request(request)	((void)(request))


#endif	/* R5_MACHINE_H */
