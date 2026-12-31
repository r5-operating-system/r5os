/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A program that sees buffers of the driver, for the tests on a PC: what
 * haiku/Mmap.cpp and the kernel's memory management do there. A program's page
 * table is a row of frame numbers here, and touching a page is a call.
 */


#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <lx/haiku.h>
#include <r5_layer_haiku.h>

#include "test.h"

#define PAGE		4096ul
#define VIEWS		32
#define VIEW_SIZE	0x1000000ul
#define VIEWS_BASE	0x20000000ul
#define CROWD		3

struct buffer {
	void* area;
	unsigned long count;
	int write;
	int users;
	pthread_mutex_t lock;
	unsigned long* held;
};

/* one area of a program */
struct view {
	struct buffer* buffer;
	unsigned long first, count;	/* pages of the view that are left */
	unsigned long* frames;
	int* types;
	int write;
};

struct request {
	struct buffer* buffer;
	struct view* view;
	unsigned long page;
	bool unlocked, shown, refused;
};

char* (*gHostCardMemory)(unsigned long long physical);

static struct view sViews[VIEWS];
/* the program's address space: to read is to use it, to write to change it */
static pthread_rwlock_t sSpace = PTHREAD_RWLOCK_INITIALIZER;
static pthread_mutex_t sTypesLock = PTHREAD_MUTEX_INITIALIZER;
static int sTypesRefused;
static unsigned long sLargestBooks;
static struct { int type, count; } sTypes[RAM_FRAMES];
static struct { char* address; unsigned long size; int stop, wrong;
	lx_thread_id threads[CROWD]; int next; } sCrowd;


/* #pragma mark - the type of a frame */


int
lx_haiku_frames_type(const unsigned long long* physical, unsigned long count,
	int type)
{
	unsigned long i;
	int error = 0;

	pthread_mutex_lock(&sTypesLock);
	if (type != LX_HAIKU_MAP_WB && sTypesRefused > 0) {
		sTypesRefused--;
		error = -ENOMEM;
	}
	for (i = 0; i < count && type != LX_HAIKU_MAP_WB; i++) {
		unsigned long frame = (physical[i] / PAGE - RAM_FIRST_FRAME)
			% RAM_FRAMES;

		if (sTypes[frame].count > 0 && sTypes[frame].type != type)
			error = -EBUSY;
	}
	for (i = 0; i < count && error == 0; i++) {
		unsigned long frame = (physical[i] / PAGE - RAM_FIRST_FRAME)
			% RAM_FRAMES;

		if (type != LX_HAIKU_MAP_WB) {
			sTypes[frame].type = type;
			sTypes[frame].count++;
		} else if (--sTypes[frame].count < 0)
			host_fail("the type of a page is taken back twice");
	}
	pthread_mutex_unlock(&sTypesLock);
	return error;
}


int
host_refuse_types(int count)
{
	int left;

	pthread_mutex_lock(&sTypesLock);
	left = sTypesRefused;
	sTypesRefused = count;
	pthread_mutex_unlock(&sTypesLock);
	return left;
}


unsigned long
host_largest_books(void)
{
	return __atomic_exchange_n(&sLargestBooks, 0, __ATOMIC_SEQ_CST);
}


bool
host_frame_has_type(unsigned long frame)
{
	bool has;

	pthread_mutex_lock(&sTypesLock);
	has = sTypes[(frame - RAM_FIRST_FRAME) % RAM_FRAMES].count != 0;
	pthread_mutex_unlock(&sTypesLock);
	return has;
}


/* #pragma mark - buffers */


static void
buffer_release(struct buffer* buffer)
{
	if (__atomic_sub_fetch(&buffer->users, 1, __ATOMIC_ACQ_REL) != 0)
		return;
	lx_haiku_buffer_unmap(buffer, 0, buffer->count);
	if (buffer->area != NULL)
		lx_mmap_end(buffer->area);
	pthread_mutex_destroy(&buffer->lock);
	free(buffer->held);
	free(buffer);
}


int
lx_haiku_mmap(void* file, unsigned long long offset, unsigned long size,
	int write, void** _address, int* _area)
{
	struct buffer* buffer;
	struct view* view = NULL;
	int error, i;

	if (size == 0 || size % PAGE != 0)
		return -EINVAL;
	buffer = calloc(1, sizeof(*buffer));
	buffer->count = size / PAGE;
	buffer->write = write;
	buffer->users = 1;
	pthread_mutex_init(&buffer->lock, NULL);
	error = lx_mmap(file, offset, size, write, buffer, &buffer->area);
	if (error != 0) {
		buffer->area = NULL;
		buffer_release(buffer);
		return error;
	}
	if (size > VIEW_SIZE)
		host_fail("the driver shows more than there is room for");
	sLargestBooks = buffer->count * sizeof(unsigned long);
	pthread_mutex_lock(&buffer->lock);
	buffer->held = calloc(buffer->count, sizeof(unsigned long));
	pthread_mutex_unlock(&buffer->lock);

	pthread_rwlock_wrlock(&sSpace);
	for (i = 0; i < VIEWS && view == NULL; i++) {
		if (sViews[i].buffer == NULL)
			view = &sViews[i];
	}
	if (view == NULL) {
		host_fail("more areas than there is room for");
		abort();
	}
	view->first = 0;
	view->count = buffer->count;
	view->frames = calloc(buffer->count, sizeof(unsigned long));
	view->types = calloc(buffer->count, sizeof(int));
	view->write = write;
	/* from here on the driver finds it */
	__atomic_store_n(&view->buffer, buffer, __ATOMIC_RELEASE);
	pthread_rwlock_unlock(&sSpace);
	*_area = view - sViews;
	*_address = (void*)(VIEWS_BASE + *_area * VIEW_SIZE);
	return 0;
}


int
lx_haiku_fault_insert(void* fault, unsigned long page,
	const unsigned long* frames, unsigned long count, int type)
{
	struct request* request = fault;
	struct buffer* buffer = request->buffer;
	unsigned long i;
	int error = 0;

	if (request->unlocked || page >= buffer->count
			|| count > buffer->count - page) {
		return -EFAULT;
	}
	pthread_mutex_lock(&buffer->lock);
	for (i = 0; i < count && error == 0; i++) {
		unsigned long long physical = frames[i] * PAGE;

		if (type != LX_HAIKU_MAP_WB && buffer->held[page + i] != frames[i]) {
			error = buffer->held[page + i] != 0 ? -EBUSY
				: lx_haiku_frames_type(&physical, 1, type);
			if (error == 0)
				buffer->held[page + i] = frames[i];
			if (error == -ENOMEM)
				request->refused = true;
		}
		if (error == 0 && request->view->frames[page + i] == 0) {
			request->view->frames[page + i] = frames[i];
			request->view->types[page + i] = type;
		}
		if (error == 0 && page + i == request->page)
			request->shown = true;
	}
	pthread_mutex_unlock(&buffer->lock);
	return error;
}


void
lx_haiku_fault_unlock(void* fault)
{
	((struct request*)fault)->unlocked = true;
	pthread_rwlock_unlock(&sSpace);
}


void
lx_haiku_buffer_unmap(void* _buffer, unsigned long page, unsigned long count)
{
	struct buffer* buffer = _buffer;
	unsigned long i;
	int view;

	pthread_mutex_lock(&buffer->lock);
	/* without books no program saw it, and the size may be anything */
	for (i = page; buffer->held != NULL && i < page + count
			&& i < buffer->count; i++) {
		for (view = 0; view < VIEWS; view++) {
			if (__atomic_load_n(&sViews[view].buffer, __ATOMIC_ACQUIRE)
					== buffer) {
				sViews[view].frames[i] = 0;
			}
		}
		if (buffer->held[i] != 0) {
			unsigned long long physical = buffer->held[i] * PAGE;

			lx_haiku_frames_type(&physical, 1, LX_HAIKU_MAP_WB);
			buffer->held[i] = 0;
		}
	}
	pthread_mutex_unlock(&buffer->lock);
}


/* #pragma mark - the program's memory; the space is locked for writing */


static struct view*
view_at(unsigned long address)
{
	unsigned long index = (address - VIEWS_BASE) / VIEW_SIZE;

	return address >= VIEWS_BASE && index < VIEWS
		&& sViews[index].buffer != NULL ? &sViews[index] : NULL;
}


static void
view_delete(struct view* view)
{
	struct buffer* buffer = view->buffer;
	unsigned long* frames = view->frames;
	int* types = view->types;

	pthread_mutex_lock(&buffer->lock);
	__atomic_store_n(&view->buffer, NULL, __ATOMIC_RELEASE);
	pthread_mutex_unlock(&buffer->lock);
	free(frames);
	free(types);
	buffer_release(buffer);
}


/* for a hole in it there would be two areas; one with less will do here */
static void
view_cut(struct view* view, unsigned long page, unsigned long count)
{
	unsigned long i;

	pthread_mutex_lock(&view->buffer->lock);
	for (i = page; i < page + count; i++)
		view->frames[i] = ~0ul;
	view->count -= count;
	pthread_mutex_unlock(&view->buffer->lock);
	if (view->count == 0)
		view_delete(view);
}


void
lx_haiku_unmap_files(void)
{
	int i;

	pthread_rwlock_wrlock(&sSpace);
	for (i = 0; i < VIEWS; i++) {
		if (sViews[i].buffer != NULL)
			view_delete(&sViews[i]);
	}
	pthread_rwlock_unlock(&sSpace);
}


/*	The program reads a word, or writes one; false when it would get a signal.
	The page cannot go while this has the lock of the buffer, as a processor
	is done with it before the kernel goes on after taking it away. */
static bool
use_word_as(char* address, unsigned int* value, bool write, bool meanwhile)
{
	for (;;) {
		unsigned long page = ((unsigned long)address - VIEWS_BASE) % VIEW_SIZE
			/ PAGE;
		struct request request = { 0 };
		struct view* view;
		unsigned long frame;
		int error;

		pthread_rwlock_rdlock(&sSpace);
		view = view_at((unsigned long)address);
		if (view == NULL || page >= view->buffer->count
				|| (write && !view->write)) {
			pthread_rwlock_unlock(&sSpace);
			return false;
		}
		request.buffer = view->buffer;
		request.view = view;
		request.page = page;
		pthread_mutex_lock(&request.buffer->lock);
		frame = view->frames[page];
		if (frame != 0 && frame != ~0ul) {
			char* place = gHostCardMemory != NULL
				? gHostCardMemory((unsigned long long)frame * PAGE) : NULL;
			unsigned int* word;

			if (place == NULL)
				place = (char*)lx_haiku_physical_map() + frame * PAGE;
			word = (unsigned int*)(place + (unsigned long)address % PAGE);

			if (meanwhile && write)
				__atomic_store_n(word, *value, __ATOMIC_RELEASE);
			else if (meanwhile)
				*value = __atomic_load_n(word, __ATOMIC_ACQUIRE);
			else if (write)
				*word = *value;
			else
				*value = *word;
		}
		pthread_mutex_unlock(&request.buffer->lock);
		if (frame != 0) {
			pthread_rwlock_unlock(&sSpace);
			return frame != ~0ul;
		}

		__atomic_add_fetch(&request.buffer->users, 1, __ATOMIC_ACQ_REL);
		error = lx_mmap_fault(request.buffer->area, page, &request);
		buffer_release(request.buffer);
		if (!request.unlocked)
			pthread_rwlock_unlock(&sSpace);
		if (request.refused && !request.shown)
			usleep(1000);
		else if (error != 0 && error != -EAGAIN)
			return false;
	}
}


static bool
use_word(char* address, unsigned int* value, bool write)
{
	return use_word_as(address, value, write, false);
}


int
host_copy(void* address)
{
	unsigned int value;

	return use_word(address, &value, false) ? 0 : 1;
}


/*	The program reads or writes a word of what lx_haiku_mmap() gave it; false when
	it would get a signal. */
bool
host_word(void* address, unsigned int* value, bool write)
{
	return use_word(address, value, write);
}


bool
host_word_meanwhile(void* address, unsigned int* value, bool write)
{
	return use_word_as(address, value, write, true);
}


void*
host_area_address(int area)
{
	return (void*)(VIEWS_BASE + area * VIEW_SIZE);
}


void
host_area_gone(void* address)
{
	pthread_rwlock_wrlock(&sSpace);
	view_delete(view_at((unsigned long)address));
	pthread_rwlock_unlock(&sSpace);
}


int
host_fault(void* address)
{
	struct request request = { 0 };
	int error;

	pthread_rwlock_rdlock(&sSpace);
	request.view = view_at((unsigned long)address);
	request.buffer = request.view->buffer;
	request.page = ((unsigned long)address - VIEWS_BASE) % VIEW_SIZE / PAGE;
	__atomic_add_fetch(&request.buffer->users, 1, __ATOMIC_ACQ_REL);
	error = lx_mmap_fault(request.buffer->area, request.page, &request);
	buffer_release(request.buffer);
	if (!request.unlocked)
		pthread_rwlock_unlock(&sSpace);
	return request.refused && !request.shown ? 0 : error;
}


int
host_page_type(void* address)
{
	unsigned long page = ((unsigned long)address - VIEWS_BASE) % VIEW_SIZE
		/ PAGE;
	struct view* view = view_at((unsigned long)address);
	int type;

	pthread_mutex_lock(&view->buffer->lock);
	type = view->frames[page] != 0 ? view->types[page] : -1;
	pthread_mutex_unlock(&view->buffer->lock);
	return type;
}


/* the pages go and come back with the new rights, as in the kernel */
static void
view_set_write(struct view* view, int write)
{
	unsigned long i;

	pthread_mutex_lock(&view->buffer->lock);
	view->write = write;
	for (i = 0; i < view->buffer->count; i++) {
		if (view->frames[i] != ~0ul)
			view->frames[i] = 0;
	}
	pthread_mutex_unlock(&view->buffer->lock);
}


/* #pragma mark - what it does */


static int
crowd_thread(void* unused)
{
	int index = __atomic_fetch_add(&sCrowd.next, 1, __ATOMIC_SEQ_CST);
	unsigned int round = 0;

	while (!__atomic_load_n(&sCrowd.stop, __ATOMIC_SEQ_CST)) {
		unsigned long at;

		round++;
		for (at = index * 4; at < sCrowd.size; at += 508) {
			unsigned int value = 0;

			if (!use_word(sCrowd.address + at, &value, false)
					|| value != round - 1
					|| !use_word(sCrowd.address + at, &round, true)) {
				__atomic_add_fetch(&sCrowd.wrong, 1, __ATOMIC_SEQ_CST);
			}
		}
	}
	return 0;
}


static long
crowd(char* address, unsigned long size)
{
	int i;

	memset(&sCrowd, 0, sizeof(sCrowd));
	sCrowd.address = address;
	sCrowd.size = size;
	for (i = 0; i < CROWD; i++) {
		sCrowd.threads[i] = lx_haiku_spawn(crowd_thread, "program",
			LX_HAIKU_PRIORITY_NORMAL, NULL);
		lx_haiku_resume(sCrowd.threads[i]);
	}
	return 0;
}


static long
words(char* address, unsigned long size, unsigned int seed, int what)
{
	unsigned long i;
	long wrong = 0;

	for (i = 0; i < size / 4; i++) {
		unsigned int value = seed + i;

		if (!use_word(address + i * 4, &value, what == PROGRAM_FILL))
			wrong++;
		else if (value != (what == PROGRAM_CHECK_ZERO ? 0 : seed + i))
			wrong++;
	}
	return wrong;
}


/* another program that sees the same buffer, from a fresh page table */
static long
fork_program(char* address, unsigned long size, unsigned int seed)
{
	struct view* view = NULL;
	struct view* parent;
	long wrong;
	int i;

	pthread_rwlock_wrlock(&sSpace);
	parent = view_at((unsigned long)address);
	for (i = 0; i < VIEWS && view == NULL; i++) {
		if (sViews[i].buffer == NULL)
			view = &sViews[i];
	}
	__atomic_add_fetch(&parent->buffer->users, 1, __ATOMIC_ACQ_REL);
	view->count = parent->count;
	view->frames = calloc(parent->buffer->count, sizeof(unsigned long));
	view->types = calloc(parent->buffer->count, sizeof(int));
	view->write = parent->write;
	__atomic_store_n(&view->buffer, parent->buffer, __ATOMIC_RELEASE);
	pthread_rwlock_unlock(&sSpace);

	address = (char*)VIEWS_BASE + (view - sViews) * VIEW_SIZE;
	wrong = words(address, size, seed, PROGRAM_CHECK)
		+ words(address, size, seed + 1, PROGRAM_FILL);
	pthread_rwlock_wrlock(&sSpace);
	view_delete(view);
	pthread_rwlock_unlock(&sSpace);
	return wrong;
}


long
host_program(int what, void* address, unsigned long size, unsigned int seed)
{
	unsigned int value = 0;
	int i;

	switch (what) {
		case PROGRAM_FILL:
		case PROGRAM_CHECK:
		case PROGRAM_CHECK_ZERO:
			return words(address, size, seed, what);
		case PROGRAM_READ:
			return use_word(address, &value, false) ? 0 : 1;
		case PROGRAM_WRITE:
			return use_word(address, &value, false)
				&& use_word(address, &value, true) ? 0 : 1;
		case PROGRAM_FORK:
			return fork_program(address, size, seed);
		case PROGRAM_CUT:
		case PROGRAM_DELETE:
			pthread_rwlock_wrlock(&sSpace);
			if (what == PROGRAM_DELETE)
				view_delete(view_at((unsigned long)address));
			else {
				view_cut(view_at((unsigned long)address),
					((unsigned long)address - VIEWS_BASE) % VIEW_SIZE / PAGE,
					size / PAGE);
			}
			pthread_rwlock_unlock(&sSpace);
			return 0;
		case PROGRAM_READ_ONLY:
		case PROGRAM_READ_WRITE:
			pthread_rwlock_wrlock(&sSpace);
			view_set_write(view_at((unsigned long)address),
				what == PROGRAM_READ_WRITE);
			pthread_rwlock_unlock(&sSpace);
			return 0;
		case PROGRAM_CROWD:
			return crowd(address, size);
		case PROGRAM_CROWD_END:
			__atomic_store_n(&sCrowd.stop, 1, __ATOMIC_SEQ_CST);
			for (i = 0; i < CROWD; i++)
				lx_haiku_wait_for_thread(sCrowd.threads[i]);
			return sCrowd.wrong;
		default:
			/* only the kernel has files, locks and rights */
			return 0;
	}
}
