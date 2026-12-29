/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Text that a driver writes for a reader (r5_file.h).
 */


#include <lx/haiku.h>
#include <r5_layer_haiku.h>


/* #pragma mark - text */


int
seq_write(struct seq_file* file, const void* data, size_t size)
{
	if (size >= file->size - file->count) {
		file->count = file->size;
		return -1;
	}
	memcpy(file->buf + file->count, data, size);
	file->count += size;
	return 0;
}


void
seq_vprintf(struct seq_file* file, const char* format, va_list args)
{
	size_t left = file->size - file->count;
	int length;

	if (left == 0)
		return;
	length = vsnprintf(file->buf + file->count, left, format, args);
	file->count += min_t(size_t, length, left);
}


void
seq_printf(struct seq_file* file, const char* format, ...)
{
	va_list args;

	va_start(args, format);
	seq_vprintf(file, format, args);
	va_end(args);
}


ssize_t
simple_read_from_buffer(void __user* to, size_t size, loff_t* position,
	const void* from, size_t available)
{
	loff_t start = *position;

	if (start < 0)
		return -EINVAL;
	if ((u64)start >= available || size == 0)
		return 0;
	size = min_t(size_t, size, available - start);
	if (copy_to_user(to, (const char*)from + start, size) != 0)
		return -EFAULT;
	*position = start + size;
	return size;
}
