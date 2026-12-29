/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Linux's own tests of its drivers are not built here (kunit/static_stub.h,
 * test.h, test-bug.h and visibility.h). A function of a driver then stays what it
 * is, no test runs, and what only a test may see is for the file alone.
 */
#ifndef R5_KUNIT_H
#define R5_KUNIT_H


struct kunit;

#define KUNIT_STATIC_STUB_REDIRECT(function, ...)	do { } while (0)
#define VISIBLE_IF_KUNIT	static
#define EXPORT_SYMBOL_IF_KUNIT(name)	struct lx_nothing

static inline struct kunit*
kunit_get_current_test(void)
{
	return NULL;
}


#endif	/* R5_KUNIT_H */
