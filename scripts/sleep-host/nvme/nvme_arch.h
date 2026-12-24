/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Stands in for compat/nvme_arch.h in scripts/test-sleep-order.sh: a write to a
 * register goes to the controller that nvme_wake_test.c plays.
 */
#ifndef __NVME_ARCH_H__
#define __NVME_ARCH_H__

#include <stdint.h>
#include <sys/user.h>

#define NVME_ARCH_64 1
#define NVME_MMIO_64BIT 1
#define nvme_wmb() __sync_synchronize()

extern void host_register_written(void);

static inline uint32_t
nvme_mmio_read_4(const volatile void* address)
{
	return *(const volatile uint32_t*)address;
}

static inline void
nvme_mmio_write_4(volatile void* address, uint32_t value)
{
	*(volatile uint32_t*)address = value;
	host_register_written();
}

static inline uint64_t
nvme_mmio_read_8(const volatile void* address)
{
	return *(const volatile uint64_t*)address;
}

static inline void
nvme_mmio_write_8(volatile void* address, uint64_t value)
{
	*(volatile uint64_t*)address = value;
	host_register_written();
}

#endif	/* __NVME_ARCH_H__ */
