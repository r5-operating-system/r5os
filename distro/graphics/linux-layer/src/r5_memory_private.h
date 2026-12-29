/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the files with the memory of the layer have of each other.
 */
#ifndef R5_MEMORY_PRIVATE_H
#define R5_MEMORY_PRIVATE_H


/* r5_shrinker.c */
extern struct list_head sShrinkers;
extern struct work_struct sShrinkWork;

bool shrink(gfp_t flags, int shift);
void low_memory(int level);


#endif	/* R5_MEMORY_PRIVATE_H */
