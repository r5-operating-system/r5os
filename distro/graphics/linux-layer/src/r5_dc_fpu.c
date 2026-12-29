/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Instead of AMD's dc_fpu.c: where its screen code begins and ends to calculate.
 * AMD counts per processor, and has nothing else run there meanwhile. In the
 * layer a thread can move halfway, and another one can come in between, so here
 * each thread counts for itself (docs/design/gpu-linux-core/KERNEL-FLOAT.md).
 */


#include <r5_linux.h>


void
dc_fpu_begin(const char* function, const int line)
{
	if (current->lx_dc_fpu_depth++ == 0)
		kernel_fpu_begin();
}


void
dc_fpu_end(const char* function, const int line)
{
	struct task_struct* task = current;

	if (WARN(task->lx_dc_fpu_depth == 0, "%s:%d ends what did not begin\n",
			function, line)) {
		return;
	}
	if (--task->lx_dc_fpu_depth == 0)
		kernel_fpu_end();
}


bool
dc_is_fp_enabled(void)
{
	return current->lx_dc_fpu_depth > 0;
}


void
dc_assert_fp_enabled(void)
{
	WARN_ON(!dc_is_fp_enabled());
}
