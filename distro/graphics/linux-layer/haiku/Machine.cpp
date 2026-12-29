/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	The processors, for r5_layer_haiku.h. */


#include <KernelExport.h>

#include <smp.h>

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
