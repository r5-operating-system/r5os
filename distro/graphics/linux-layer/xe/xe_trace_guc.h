/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * In the place of Linux's file of this name, which is GPL and was not opened:
 * messages to and from the GuC, the card's own processor. See xe_trace.h.
 */
#ifndef R5_XE_TRACE_GUC_H
#define R5_XE_TRACE_GUC_H


#include "xe_trace.h"


#define trace_xe_guc_ct_g2h_flow_control(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_guc_ct_h2g_flow_control(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_guc_ctb_g2h(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_guc_ctb_h2g(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_guc_engine_activity(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_guc_ctb_h2g_enabled()	false


#endif	/* R5_XE_TRACE_GUC_H */
