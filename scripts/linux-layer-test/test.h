/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef LINUX_LAYER_TEST_H
#define LINUX_LAYER_TEST_H

/* host.c: seen by both sides, so only plain C types */
void host_fail(const char* what);
void host_expect_warnings(int count);
void host_signal(int thread);
long host_allocations(void);
unsigned long host_frames_used(void);
void host_allow_frames(unsigned long count);
void host_low_memory(int level);
int host_regions(void);
/* this thread is an interrupt: it may not wait */
extern __thread int gHostInterrupt;

/* host_card.c */
void host_card_plug(void);
void host_card_reset(void);
void host_card_busy(_Bool busy);
_Bool host_card_interrupt(void);
int host_map_type(const void* address);
int host_maps(void);
void host_dma_mode(int mode);
void host_dma_allow(int count);
int host_dma_left(void);
char* host_card_sees(unsigned long long address, _Bool write);

/* test.c */
void layer_test(int seconds);

/* card.c */
void test_card(void);

/* linux.c */
void test_linux(void);

/* memory.c */
void test_memory(void);
void test_scatterlist(void);
void test_tree(void);
void test_xarray(void);
void test_xarray_readers(void);

/* for the Linux side */
#ifdef R5_LINUX_H
#define CHECK(c) \
	do { \
		if (!(c)) \
			host_fail(__FILE_NAME__ ":" __stringify(__LINE__) ": " #c); \
	} while (0)
#endif

#endif	/* LINUX_LAYER_TEST_H */
