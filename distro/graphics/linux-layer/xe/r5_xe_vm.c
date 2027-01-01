/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * xe's xe_vm.c as it is, but the buffers of a job get their place without waiting
 * for other jobs (r5_xe_exec.c). A change of the addresses may still wait.
 */


#include "xe_bo.h"
#include "xe_vm.h"

#include "r5_xe.h"


static int
r5_bo_validate(struct xe_bo* bo, struct xe_vm* vm, bool evict, struct drm_exec* exec)
{
	struct ttm_operation_ctx how = {
		.interruptible = true,
		.no_wait_gpu = true,
		.gfp_retry_mayfail = true,
		.allow_res_evict = evict,
	};
	int status;

	if (vm == NULL || exec == NULL || (exec->flags & R5_XE_EXEC_NO_WAIT) == 0)
		return xe_bo_validate(bo, vm, evict, exec);
	if (xe_bo_is_pinned(bo))
		return 0;

	/* the rest of xe_bo_validate() */
	how.resv = xe_vm_resv(vm);
	xe_vm_set_validating(vm, evict);
	status = ttm_bo_validate(&bo->ttm, &bo->placement, &how);
	xe_vm_clear_validating(vm, evict);
	return status;
}


#define xe_bo_validate r5_bo_validate
#include "xe_vm.c"
