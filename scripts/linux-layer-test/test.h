/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef LINUX_LAYER_TEST_H
#define LINUX_LAYER_TEST_H

/* host.c: seen by both sides, so only plain C types */
void host_fail(const char* what);
void host_signal(int thread);
long host_allocations(void);

/* test.c */
void layer_test(int seconds);

#endif	/* LINUX_LAYER_TEST_H */
