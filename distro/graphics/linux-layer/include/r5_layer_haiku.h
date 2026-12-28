/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What R5's part of the layer needs from Haiku's kernel, next to
 * lx/haiku.h. Seen by both sides, so only plain C types. A status is 0 or a
 * negative Linux error number.
 */
#ifndef R5_LAYER_HAIKU_H
#define R5_LAYER_HAIKU_H

#ifdef __cplusplus
extern "C" {
#endif

/* where the kernel sees physical address 0 */
void* lx_haiku_physical_map(void);

/* address space without memory; the second gives a part of it zeroed memory
 * that stays in place. Offset and size are whole pages */
void* lx_haiku_reserve(unsigned long size);
int lx_haiku_reserve_back(void* base, unsigned long offset, unsigned long size);
void lx_haiku_reserve_free(void* base);

/* gives back frames of lx_haiku_pages_alloc(), all of a run or some of it */
void lx_haiku_frames_free(unsigned long frame, unsigned long count);

#ifdef __cplusplus
}
#endif

#endif	/* R5_LAYER_HAIKU_H */
