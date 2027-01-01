/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef LINUX_LAYER_TEST_H
#define LINUX_LAYER_TEST_H


#ifdef __cplusplus
#define _Bool bool
#endif

/* host.c: seen by both sides, so only plain C types */
void host_fail(const char* what);
void host_expect_warnings(int count);
void host_allow_warnings(int count);
void host_leaves(int blocks);
/* false: this thread takes no signals, as in Haiku's kernel */
_Bool host_signal(int thread);
/* from now on, or no longer, this thread is being killed */
void host_kill(_Bool killed);
long host_allocations(void);
unsigned long host_frames_used(void);
void host_allow_frames(unsigned long count);
/* who waits for frames gets them */
void host_frames_come(void);
void host_low_memory(int level);
/* so many requests for memory that may not wait fail */
void host_refuse_memory(int count);
/* the same for the calling thread only, and also when it may wait */
void host_refuse_me(int count);
/* the caller is an ordinary program */
void host_not_root(int notRoot);
/* each time this thread wakes another one it first takes so long */
void host_slow_signals(int ms);
/* on how many processors a call for all of them runs */
int host_cpus(void);
int host_regions(void);
/* writes down how much memory the system uses after that part */
void host_note_memory(int round, const char* part);
/* the heap gives back what it keeps for the next time */
void host_empty_heap(void);
/* whether it has memory below 4 GiB to give */
_Bool host_has_low_memory(void);
/* this thread is an interrupt: it may not wait */
extern __thread int gHostInterrupt;
/* memory that a card has itself, where a program may see it; NULL is the computer's */
extern char* (*gHostCardMemory)(unsigned long long physical);

/* calls entry() on a thread that the layer takes for one of that team. It is one
   of the kernel, so there is no program and no memory of one */
void host_in_team(int team, void (*entry)(void));
/* calls entry() in a second program with memory of its own at TEST_USER_BASE,
   and answers which team that is. Everything else runs in the first one */
int host_in_program(void (*entry)(void));
/* only on a PC */
#define HOST_FIRST_PROGRAM	1000
#define HOST_SECOND_PROGRAM	1001

/* host_user.c: a program's memory of four pages. The third cannot be written
   to and the fourth is not there. */
#define TEST_USER_BASE	0x10000000ul
#define TEST_USER_PAGES	4
/* where the test finds what the program that calls has at that place */
char* host_user(unsigned long offset);

/* host_mmap.c: a program does this with a buffer it sees, and the answer is how
   often it went wrong */
enum {
	PROGRAM_FILL = 1,	/* writes words that count up from the seed */
	PROGRAM_CHECK,		/* expects those */
	PROGRAM_CHECK_ZERO,
	PROGRAM_READ,		/* one word; 1 when it gets a signal */
	PROGRAM_WRITE,
	PROGRAM_FORK,		/* the child checks, and fills with the seed + 1 */
	PROGRAM_CUT,		/* unmaps this part */
	PROGRAM_DELETE,
	PROGRAM_TAKE_RIGHTS,	/* tries to get the right to write */
	PROGRAM_READ_ONLY,	/* gives up the right to write */
	PROGRAM_READ_WRITE,	/* takes it again */
	PROGRAM_HABITS,		/* uses it for files, and as a lock */
	PROGRAM_CROWD,		/* threads read and write until the next one */
	PROGRAM_CROWD_END
};
long host_program(int what, void* address, unsigned long size,
	unsigned int seed);
/* how the program sees that page now: LX_HAIKU_MAP_*, or -1 when it is not
   there */
int host_page_type(void* address);
/* the computer goes off: after all checks, and the test ends with it */
extern void (*gHostPowerOff)(void);
/* the pages that the kernel of the tests has */
#define RAM_FIRST_FRAME	0x140000ul
#define RAM_FRAMES		49152ul
_Bool host_frame_has_type(unsigned long frame);
/* so many times there is no memory to give frames a type; the answer is how many
   were left of the last time */
int host_refuse_types(int count);
#ifndef TEST_IN_KERNEL
/* the same for the memory of the table of pages */
int host_refuse_backing(int count);
#endif
/* touches the page once, as the program would: 0 when it may go on */
int host_fault(void* address);
/* the kernel reads a word of the program there: 0 when it could */
int host_copy(void* address);
/* where the program sees an area of lx_haiku_mmap(); it reads or writes a word
   there, false when it would get a signal; it deletes the area */
void* host_area_address(int area);
_Bool host_word(void* address, unsigned int* value, _Bool write);
/* the same while the card works with that word */
_Bool host_word_meanwhile(void* address, unsigned int* value, _Bool write);
void host_area_gone(void* address);
/* LOOK is in the environment: who tests wants to see what happens */
int host_looks(void);
/* threads that nobody waited for: their code would go with the add-on */
int host_threads_left(void);
/* this thread is of that program from now on */
void host_be_team(int team);
/* the largest that a mapping asked for its books since the last call */
unsigned long host_largest_books(void);

/* host_card.c */
void host_card_plug(void);
void host_card_reset(void);
void host_card_busy(_Bool busy);
/* no: its ROM says no size */
void host_card_rom(_Bool there);
_Bool host_card_interrupt(void);
int host_map_type(const void* address);
int host_maps(void);
void host_dma_mode(int mode);
void host_dma_allow(int count);
int host_dma_left(void);
char* host_card_sees(unsigned long long address, _Bool write);

/* test.c */
void layer_start(void);
void layer_end(void);
void layer_test(int seconds, int rounds, int repeats);
/* between layer_start() and layer_end(): all of the tests with buffers in a
   program's memory, or only buffers that come and go */
void layer_buffers(_Bool all, int rounds);

/* promises.c */
void test_promises(void);
void test_signal_and_locks(void);
void start_rcu_row(void);
void check_rcu_row(void);

int run_threads(int count, int (*entry)(void*));

/* card.c */
void test_card(void);
/* what of it needs no made-up card */
void test_devices(void);

/* shell.cpp, only on a PC */
void test_shell(void);

/* qemu_card.c */
void test_qemu_card(void);

/* files.c */
void test_user_memory(void);
void test_files(void);
void test_file_numbers(void);
void test_file_pages(void);
void test_file_pages_crowd(void);
void test_firmware(void);
void test_lru(void);

/* mmap.c */
void test_mmap(void);
void test_mmap_often(void);

/* linux.c, drm.c and share.c */
void test_linux(void);
void test_drm_device(void);
void test_vma_manager(void);
void test_share(void);

/* core.c, ttm.c and screen.c */
void test_drm_core(void);
void test_buddy(void);
void test_ttm(void);
void test_no_screen(void);

/* memory.c */
void test_memory(void);
void test_scatterlist(void);
void test_tree(void);
void test_names(void);
/* calculate.c */
void test_calculating(void);
/* what amd_clocks() gives in a program that starts */
unsigned long long host_clocks(void);
/* The program of host_in_program() rounds down, and wants a signal when
   something is divided by zero */
#define TEST_PROGRAM_MXCSR		0x3d80
#define TEST_PROGRAM_CONTROL	0x067f
/* amd.c */
void test_amd_names(void);
void test_xarray(void);
void test_xarray_readers(void);

/* for the Linux side */
#ifdef R5_LINUX_H
#define CHECK(c) \
	do { \
		if (!(c)) \
			host_fail(__FILE_NAME__ ":" __stringify(__LINE__) ": " #c); \
	} while (0)

/* the same, and answers whether it is so: for what the next lines cannot do
   without, because a wrong pointer stops R5 and leaves no line in the log */
#define HOLDS(c) \
	({ \
		const bool __holds = (c); \
		if (!__holds) \
			host_fail(__FILE_NAME__ ":" __stringify(__LINE__) ": " #c); \
		__holds; \
	})

/* ttm.c: shows the pages that TTM gives a card, one by one; low: below 4 GiB */
void test_ttm_addresses(struct device* device, bool low,
	void (*look)(dma_addr_t address, void* memory));
#endif


#endif	/* LINUX_LAYER_TEST_H */
