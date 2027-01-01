/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * In the place of Linux's file of this name, which is GPL and was not opened.
 * There xe passes a part of the card on to another driver of Linux, which reads
 * measurements of the maker. R5 has no such driver. Written from the calls in
 * xe_device.c, xe_pcode.c and xe_survivability_mode.c, which are MIT.
 */
#ifndef R5_XE_VSEC_H
#define R5_XE_VSEC_H


#include <linux/types.h>


struct device;
struct xe_device;


static inline void
xe_vsec_init(struct xe_device* xe)
{
}


/* how many bytes were read, or an error */
static inline int
xe_pmt_telem_read(struct device* device, u32 guid, u64* data, loff_t offset, u32 bytes)
{
	return -ENODEV;
}


#endif	/* R5_XE_VSEC_H */
