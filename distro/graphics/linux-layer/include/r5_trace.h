/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The events that a driver describes for Linux's log of events
 * (linux/tracepoint.h, trace/define_trace.h). R5 has no such log. A description
 * becomes a function that does nothing, so the compiler still checks every call.
 */
#ifndef R5_TRACE_H
#define R5_TRACE_H


#define TP_PROTO(...)	__VA_ARGS__
#define TP_ARGS(...)	__VA_ARGS__

/* what an event keeps and how it is shown is not read at all */
#define TRACE_EVENT(name, parameters, ...) \
	static inline void \
	trace_##name(parameters) \
	{ \
	} \
	static inline bool \
	trace_##name##_enabled(void) \
	{ \
		return false; \
	} \
	struct lx_nothing
#define TRACE_EVENT_CONDITION	TRACE_EVENT

/* several events that look the same */
#define DECLARE_EVENT_CLASS(name, ...)	struct lx_nothing
#define DEFINE_EVENT(class, name, parameters, ...) \
	TRACE_EVENT(name, TP_PROTO(parameters))
#define DEFINE_EVENT_PRINT	DEFINE_EVENT
#define EXPORT_TRACEPOINT_SYMBOL_GPL(name)	struct lx_nothing


#endif	/* R5_TRACE_H */
