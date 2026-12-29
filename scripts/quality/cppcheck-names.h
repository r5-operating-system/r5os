/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * For cppcheck only, which reads a C file without its headers. Without these it
 * takes sizeof(*new) and the start of a loop for reading a pointer that has no
 * value yet. The real ones are in distro/graphics/linux-layer/include.
 */

#ifndef R5_CPPCHECK_NAMES_H
#define R5_CPPCHECK_NAMES_H

#define kmalloc_obj(o, ...)				r5_memory_of(sizeof(o))
#define kzalloc_obj(o, ...)				r5_empty_memory_of(sizeof(o))
#define kzalloc_flex(o, member, count, ...) \
	r5_empty_memory_of(sizeof(o) + (count))

#define list_for_each_entry(at, head, member) \
	for (at = r5_first_of(head); r5_is_entry(at); at = r5_next_of(at))
#define list_for_each_entry_reverse(at, head, member) \
	list_for_each_entry(at, head, member)
#define list_for_each_entry_rcu(at, head, member, ...) \
	list_for_each_entry(at, head, member)
#define list_for_each_entry_safe(at, after, head, member) \
	for (at = r5_first_of(head), after = r5_next_of(at); r5_is_entry(at); \
		at = after, after = r5_next_of(at))

#endif
