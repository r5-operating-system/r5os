/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Only for a file that asks for it: a file of AMD's has a sort() of its own.
 */
#ifndef R5_LINUX_SORT_H
#define R5_LINUX_SORT_H


#define sort(base, count, size, compare, swap) \
	((void)(swap), qsort(base, count, size, compare))


#endif	/* R5_LINUX_SORT_H */
