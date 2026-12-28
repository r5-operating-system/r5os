/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Messages of the layer, on lx/haiku.h.
 */

#include <lx/haiku.h>


int
_printk(const char* format, ...)
{
	char line[256];
	va_list args;
	int length;

	/* Linux puts the level in front: a 1 and one character */
	if (format[0] == '\1' && format[1] != '\0')
		format += 2;
	va_start(args, format);
	length = vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	lx_haiku_log(line);
	return length;
}


void
lx_panic(const char* format, ...)
{
	char line[256];
	va_list args;

	va_start(args, format);
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	lx_haiku_panic(line);
}


void
lx_warn(const char* file, int line, const char* function, const char* condition)
{
	_printk("warning at %s:%d %s(): %s\n", file, line, function, condition);
	lx_haiku_dump_stack();
}


void
refcount_warn_saturate(refcount_t* count, enum refcount_saturation_type type)
{
	/* stays far from zero, so the object leaks instead of being freed twice */
	refcount_set(count, REFCOUNT_SATURATED);
	_printk("reference count wrong (%d)\n", (int)type);
	lx_haiku_dump_stack();
}


ssize_t
strscpy(char* to, const char* from, size_t size)
{
	size_t length;

	if (size == 0)
		return -E2BIG;
	for (length = 0; length < size - 1 && from[length] != '\0'; length++)
		to[length] = from[length];
	to[length] = '\0';
	return from[length] == '\0' ? (ssize_t)length : -E2BIG;
}
