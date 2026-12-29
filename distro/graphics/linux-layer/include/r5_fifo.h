/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A row of bytes that is written at one end and read at the other
 * (linux/kfifo.h). Written from how the MIT files of amdgpu use it.
 */
#ifndef R5_FIFO_H
#define R5_FIFO_H


/* Both counters only go up. Their difference is what is in it, also after they
 * passed the highest number, because the size is a power of two. */
struct kfifo {
	u8* lx_data;
	unsigned int lx_size;
	unsigned int lx_in;
	unsigned int lx_out;
};

/* one with its memory inside, for "count" things of a type */
#define DECLARE_KFIFO(name, type, count) \
	struct { \
		struct kfifo lx_fifo; \
		type lx_place[count]; \
	} name
#define INIT_KFIFO(name) \
	do { \
		BUILD_BUG_ON_NOT_POWER_OF_2(sizeof((name).lx_place)); \
		(name).lx_fifo = (struct kfifo) { \
			(u8*)(name).lx_place, sizeof((name).lx_place), 0, 0 }; \
	} while (0)

/* the size is rounded up to a power of two */
int kfifo_alloc(struct kfifo* fifo, unsigned int size, gfp_t flags);
void kfifo_free(struct kfifo* fifo);

/* How many bytes went in or came out: as many as there were room or bytes for.
 * Who calls keeps others away. */
unsigned int kfifo_in(struct kfifo* fifo, const void* bytes,
	unsigned int count);
unsigned int kfifo_out(struct kfifo* fifo, void* bytes, unsigned int count);
/* the same, and it stays in */
unsigned int kfifo_out_peek(struct kfifo* fifo, void* bytes,
	unsigned int count);

/* with a spin lock around it */
unsigned int kfifo_in_spinlocked(struct kfifo* fifo, const void* bytes,
	unsigned int count, spinlock_t* lock);
unsigned int kfifo_out_spinlocked(struct kfifo* fifo, void* bytes,
	unsigned int count, spinlock_t* lock);


static inline unsigned int
kfifo_len(const struct kfifo* fifo)
{
	return READ_ONCE(fifo->lx_in) - READ_ONCE(fifo->lx_out);
}


#endif	/* R5_FIFO_H */
