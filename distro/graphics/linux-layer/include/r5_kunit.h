/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Linux's own tests of its drivers are not built here (kunit/static_stub.h,
 * test.h, test-bug.h and visibility.h). A function of a driver then stays what it
 * is, and no test runs. The rest of visibility.h is in r5_screen.h.
 */
#ifndef R5_KUNIT_H
#define R5_KUNIT_H


struct kunit;

#define KUNIT_STATIC_STUB_REDIRECT(function, ...)	do { } while (0)
/* tests/xe_test.h of xe: what stands in these is only there in a test */
#define XE_TEST_DECLARE(...)
#define XE_TEST_ONLY(condition)		false

static inline struct kunit*
kunit_get_current_test(void)
{
	return NULL;
}


#endif	/* R5_KUNIT_H */
