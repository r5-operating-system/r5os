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

void host_in_team(int team, void (*entry)(void));

/* host_user.c: a program's memory of four pages. The third cannot be written
   to and the fourth is not there. */
#define USER_BASE	0x10000000ul
#define USER_PAGES	4
/* where the test finds what the program has at that place */
char* host_user(unsigned long offset);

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

int run_threads(int count, int (*entry)(void*));

/* card.c */
void test_card(void);

/* files.c */
void test_user_memory(void);
void test_files(void);
void test_file_numbers(void);
void test_file_pages(void);
void test_file_pages_crowd(void);
void test_firmware(void);
void test_lru(void);

/* linux.c and share.c */
void test_linux(void);
void test_share(void);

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
