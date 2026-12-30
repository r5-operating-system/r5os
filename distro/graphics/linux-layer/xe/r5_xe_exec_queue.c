/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * xe's xe_exec_queue.c as it is, but the list of engines for a new queue is in the
 * kernel's memory. No call of a program ends up in here.
 */



#include <linux/uaccess.h>


#undef copy_from_user
#define copy_from_user(to, from, size) \
	({ memcpy(to, (const void*)(uintptr_t)(from), size); 0ul; })

#include "xe_exec_queue.c"
