/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * R5 stand-in for <linux/errno.h>. On a Linux host the C library includes
 * <linux/errno.h> itself, so the real one is passed on when it exists; the
 * names Display Core uses come from <errno.h> either way.
 */
#ifndef R5_COMPAT_LINUX_ERRNO_H
#define R5_COMPAT_LINUX_ERRNO_H
#if defined(__has_include_next)
#if __has_include_next(<linux/errno.h>)
#include_next <linux/errno.h>
#endif
#endif
#endif
