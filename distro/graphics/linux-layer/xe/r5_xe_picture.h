/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The picture that the computer's firmware left on the screen, while xe runs
 * without its screen code.
 */
#ifndef R5_XE_PICTURE_H
#define R5_XE_PICTURE_H


#include <linux/types.h>

struct xe_device;


/* where the processor writes it; 0 bytes when nobody knows, or there is none */
void r5_xe_picture_is_at(u64 start, u64 bytes);
/* before xe gives anybody memory, and before it empties its table of addresses */
int r5_xe_keep_picture(struct xe_device* xe);


#endif	/* R5_XE_PICTURE_H */
