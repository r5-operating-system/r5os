/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Stands in for compat/nvme_mem.h: nvme_wake_test.c allocates the memory.
 */
#ifndef __NVME_MEMORY_H_
#define __NVME_MEMORY_H_

#include <stdint.h>

typedef uint64_t phys_addr_t;

#define nvme_node_max()		(1)
#define NVME_NODE_MAX		(1)
#define nvme_node_id()		(0)

#endif	/* __NVME_MEMORY_H_ */
