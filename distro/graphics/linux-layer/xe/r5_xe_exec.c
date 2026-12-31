/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * xe's xe_exec.c as it is, but a job does not wait for other jobs to make room for
 * its buffers. The shell holds the lock of the card meanwhile, so it hears "busy"
 * and asks again later. r5_xe_vm.c has the other half.
 */


#include "xe_validation.h"

#include "r5_xe.h"


/* the flags of an exec go with it to where its buffers get their place */
#define xe_validation_exec_lock(context, exec, device) \
	({ \
		(exec)->flags |= R5_XE_EXEC_NO_WAIT; \
		xe_validation_exec_lock(context, exec, device); \
	})

#include "xe_exec.c"
