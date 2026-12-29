/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A row of bytes that is written at one end and read at the other
 * (r5_fifo.h).
 */


#include <linux/kfifo.h>


int
kfifo_alloc(struct kfifo* fifo, unsigned int size, gfp_t flags)
{
	*fifo = (struct kfifo) {};
	if (size == 0 || size > 1u << 31)
		return -EINVAL;
	size = roundup_pow_of_two(size);
	fifo->lx_data = kmalloc(size, flags);
	if (fifo->lx_data == NULL)
		return -ENOMEM;
	fifo->lx_size = size;
	return 0;
}


void
kfifo_free(struct kfifo* fifo)
{
	kfree(fifo->lx_data);
	*fifo = (struct kfifo) {};
}


unsigned int
kfifo_in(struct kfifo* fifo, const void* bytes, unsigned int count)
{
	unsigned int start, first;

	count = min(count, fifo->lx_size - kfifo_len(fifo));
	if (count == 0)
		return 0;
	start = fifo->lx_in & (fifo->lx_size - 1);
	first = min(count, fifo->lx_size - start);
	memcpy(fifo->lx_data + start, bytes, first);
	memcpy(fifo->lx_data, (const u8*)bytes + first, count - first);
	WRITE_ONCE(fifo->lx_in, fifo->lx_in + count);
	return count;
}


unsigned int
kfifo_out_peek(struct kfifo* fifo, void* bytes, unsigned int count)
{
	unsigned int start, first;

	count = min(count, kfifo_len(fifo));
	if (count == 0)
		return 0;
	start = fifo->lx_out & (fifo->lx_size - 1);
	first = min(count, fifo->lx_size - start);
	memcpy(bytes, fifo->lx_data + start, first);
	memcpy((u8*)bytes + first, fifo->lx_data, count - first);
	return count;
}


unsigned int
kfifo_out(struct kfifo* fifo, void* bytes, unsigned int count)
{
	count = kfifo_out_peek(fifo, bytes, count);
	WRITE_ONCE(fifo->lx_out, fifo->lx_out + count);
	return count;
}


unsigned int
kfifo_in_spinlocked(struct kfifo* fifo, const void* bytes, unsigned int count,
	spinlock_t* lock)
{
	unsigned long flags;

	spin_lock_irqsave(lock, flags);
	count = kfifo_in(fifo, bytes, count);
	spin_unlock_irqrestore(lock, flags);
	return count;
}


unsigned int
kfifo_out_spinlocked(struct kfifo* fifo, void* bytes, unsigned int count,
	spinlock_t* lock)
{
	unsigned long flags;

	spin_lock_irqsave(lock, flags);
	count = kfifo_out(fifo, bytes, count);
	spin_unlock_irqrestore(lock, flags);
	return count;
}
