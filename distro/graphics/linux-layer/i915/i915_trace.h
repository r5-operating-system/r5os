/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * In the place of Linux's file of this name, which is GPL and which the author
 * of this one did not open. There it tells Linux's log of events what i915
 * does with contexts, buffers and requests; R5 has no such log. Written from
 * the calls in the files of i915 that are MIT: the name of a macro is theirs,
 * the names of its arguments say what those files hand over.
 */
#ifndef R5_I915_TRACE_H
#define R5_I915_TRACE_H


/* trace_i915_reg_rw(); vlv_suspend.c gets it from here */
#include "intel_uncore_trace.h"


/* a context of a program, and its address space */
#define trace_i915_context_create(context)	((void)(context))
#define trace_i915_context_free(context)	((void)(context))
#define trace_i915_ppgtt_create(space)		((void)(space))
#define trace_i915_ppgtt_release(space)		((void)(space))

/* buffers */
#define trace_i915_gem_object_create(object)	((void)(object))
#define trace_i915_gem_object_destroy(object)	((void)(object))
#define trace_i915_gem_object_clflush(object)	((void)(object))
#define trace_i915_gem_object_fault(object, page, isGTT, isWrite) \
	((void)(object), (void)(page), (void)(isGTT), (void)(isWrite))
#define trace_i915_gem_object_pread(object, offset, size) \
	((void)(object), (void)(offset), (void)(size))
#define trace_i915_gem_object_pwrite(object, offset, size) \
	((void)(object), (void)(offset), (void)(size))
#define trace_i915_gem_shrink(device, target, flags) \
	((void)(device), (void)(target), (void)(flags))

/* their places in an address space */
#define trace_i915_vma_bind(vma, flags)		((void)(vma), (void)(flags))
#define trace_i915_vma_unbind(vma)			((void)(vma))
#define trace_i915_gem_evict(space, size, alignment, flags) \
	((void)(space), (void)(size), (void)(alignment), (void)(flags))
#define trace_i915_gem_evict_node(space, node, flags) \
	((void)(space), (void)(node), (void)(flags))
#define trace_i915_gem_evict_vm(space)		((void)(space))

/* requests: work for the card */
#define trace_i915_request_queue(request, flags) \
	((void)(request), (void)(flags))
#define trace_i915_request_add(request)			((void)(request))
#define trace_i915_request_submit(request)		((void)(request))
#define trace_i915_request_guc_submit(request)	((void)(request))
#define trace_i915_request_execute(request)		((void)(request))
#define trace_i915_request_in(request, port) \
	((void)(request), (void)(port))
#define trace_i915_request_out(request)			((void)(request))
#define trace_i915_request_retire(request)		((void)(request))
#define trace_i915_request_wait_begin(request, flags) \
	((void)(request), (void)(flags))
#define trace_i915_request_wait_end(request)	((void)(request))

/* a context as the card has it */
#define trace_intel_context_create(context)			((void)(context))
#define trace_intel_context_free(context)			((void)(context))
#define trace_intel_context_do_pin(context)			((void)(context))
#define trace_intel_context_do_unpin(context)		((void)(context))
#define trace_intel_context_ban(context)			((void)(context))
#define trace_intel_context_reset(context)			((void)(context))
#define trace_intel_context_register(context)		((void)(context))
#define trace_intel_context_deregister(context)		((void)(context))
#define trace_intel_context_deregister_done(context)	((void)(context))
#define trace_intel_context_fence_release(context)	((void)(context))
#define trace_intel_context_sched_enable(context)	((void)(context))
#define trace_intel_context_sched_disable(context)	((void)(context))
#define trace_intel_context_sched_done(context)		((void)(context))
#define trace_intel_context_set_prio(context)		((void)(context))
#define trace_intel_context_steal_guc_id(context)	((void)(context))


#endif	/* R5_I915_TRACE_H */
