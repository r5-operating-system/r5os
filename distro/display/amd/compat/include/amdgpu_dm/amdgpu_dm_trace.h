/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * R5 stand-in for amdgpu_dm_trace.h: the Linux trace points Display Core
 * calls are not used in R5; each one is empty.
 */
#ifndef R5_COMPAT_AMDGPU_DM_TRACE_H
#define R5_COMPAT_AMDGPU_DM_TRACE_H
#include "r5_linux_compat.h"
#define trace_amdgpu_dm_dc_clocks_state(...) do {} while (0)
#define trace_amdgpu_dm_dc_pipe_state(...) do {} while (0)
#define trace_amdgpu_dm_dce_clocks_state(...) do {} while (0)
#define trace_dcn_fpu(...) do {} while (0)
#define trace_dcn_optc_lock_unlock_state(...) do {} while (0)
#endif
