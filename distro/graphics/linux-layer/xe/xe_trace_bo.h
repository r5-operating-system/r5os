/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * In the place of Linux's file of this name, which is GPL and was not opened:
 * buffers, address spaces and their mappings. See xe_trace.h.
 */
#ifndef R5_XE_TRACE_BO_H
#define R5_XE_TRACE_BO_H


#include "xe_trace.h"


#define trace_xe_bo_cpu_fault(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_bo_create(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_bo_move(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_bo_validate(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_vm_cpu_bind(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_vm_create(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_vm_free(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_vm_kill(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_vm_ops_fail(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_vm_rebind_worker_enter(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_vm_rebind_worker_exit(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_vm_rebind_worker_retry(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_vma_bind(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_vma_evict(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_vma_invalidate(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_vma_pagefault(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_vma_pf_bind(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_vma_rebind_exec(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_vma_rebind_worker(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_vma_unbind(...)	R5_XE_NO_TRACE(__VA_ARGS__)


#endif	/* R5_XE_TRACE_BO_H */
