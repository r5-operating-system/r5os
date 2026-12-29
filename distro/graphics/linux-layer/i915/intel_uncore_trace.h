/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * In the place of Linux's file of this name, which is GPL and was not opened.
 * There it writes every register that i915 reads or writes to Linux's log of
 * events. Written from the calls in intel_uncore.c, which is MIT.
 */
#ifndef R5_INTEL_UNCORE_TRACE_H
#define R5_INTEL_UNCORE_TRACE_H


#define trace_i915_reg_rw(isWrite, reg, value, size, trace) \
	((void)(reg), (void)(value), (void)(trace))


#endif	/* R5_INTEL_UNCORE_TRACE_H */
