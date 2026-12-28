/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The memory of the program that calls the driver: r5_user.h.
 */


#include <lx/haiku.h>


bool
lx_access_ok(const void __user* address, unsigned long size)
{
	/* nothing is allowed everywhere, also at NULL */
	return size == 0 || lx_haiku_is_user_address(address, size) != 0;
}


bool
lx_copy_from_user_or_keep(void* to, const void __user* from, unsigned long size)
{
	return size <= INT_MAX && access_ok(from, size)
		&& lx_haiku_user_memcpy(to, from, size) == 0;
}


unsigned long
copy_from_user(void* to, const void __user* from, unsigned long size)
{
	if (lx_copy_from_user_or_keep(to, from, size))
		return 0;

	/* a caller that forgets to look finds nothing of the kernel's */
	if (!WARN_ON(size > INT_MAX))
		memset(to, 0, size);
	return size;
}


unsigned long
copy_to_user(void __user* to, const void* from, unsigned long size)
{
	if (WARN_ON(size > INT_MAX) || !access_ok(to, size)
			|| lx_haiku_user_memcpy(to, from, size) != 0) {
		return size;
	}
	return 0;
}


unsigned long
clear_user(void __user* to, unsigned long size)
{
	static const char kZeros[256];

	if (!access_ok(to, size))
		return size;
	while (size > 0) {
		unsigned long part = min(size, sizeof(kZeros));

		if (copy_to_user(to, kZeros, part) != 0)
			break;
		to = (char __user*)to + part;
		size -= part;
	}
	return size;
}


/*	The length without the zero. "size" when there was no zero in that many
	bytes, and then "to" has none either. */
long
strncpy_from_user(char* to, const char __user* from, long size)
{
	long length;

	for (length = 0; length < size; length++) {
		if (get_user(to[length], from + length) != 0)
			return -EFAULT;
		if (to[length] == '\0')
			break;
	}
	return length;
}


int
check_zeroed_user(const void __user* from, size_t size)
{
	unsigned char buffer[64];

	while (size > 0) {
		size_t part = min(size, sizeof(buffer));
		size_t i;

		if (copy_from_user(buffer, from, part) != 0)
			return -EFAULT;
		for (i = 0; i < part; i++) {
			if (buffer[i] != 0)
				return 0;
		}
		from = (const char __user*)from + part;
		size -= part;
	}
	return 1;
}


int
copy_struct_from_user(void* to, size_t size, const void __user* from,
	size_t user_size)
{
	size_t both = min(size, user_size);

	if (user_size > size) {
		int zero = check_zeroed_user((const char __user*)from + size,
			user_size - size);
		if (zero <= 0)
			return zero < 0 ? zero : -E2BIG;
	}
	memset((char*)to + both, 0, size - both);
	return copy_from_user(to, from, both) != 0 ? -EFAULT : 0;
}


static void*
duplicate(const void __user* from, size_t size, size_t extra)
{
	char* copy;

	/* the size is the program's; it may be nonsense */
	if (size > INT_MAX)
		return ERR_PTR(-ENOMEM);
	if (!access_ok(from, size))
		return ERR_PTR(-EFAULT);
	copy = kvmalloc(size + extra, GFP_KERNEL | __GFP_NOWARN);
	if (copy == NULL)
		return ERR_PTR(-ENOMEM);
	if (copy_from_user(copy, from, size) != 0) {
		kvfree(copy);
		return ERR_PTR(-EFAULT);
	}
	memset(copy + size, 0, extra);
	return copy;
}


void*
memdup_user(const void __user* from, size_t size)
{
	return duplicate(from, size, 0);
}


void*
memdup_user_nul(const void __user* from, size_t size)
{
	return duplicate(from, size, 1);
}


char*
strndup_user(const char __user* from, long size)
{
	char* copy;
	long length;

	if (size <= 0 || size > PAGE_SIZE)
		return ERR_PTR(-EINVAL);
	copy = kmalloc(size, GFP_KERNEL);
	if (copy == NULL)
		return ERR_PTR(-ENOMEM);
	length = strncpy_from_user(copy, from, size);
	if (length < 0 || length == size) {
		kfree(copy);
		return ERR_PTR(length < 0 ? length : -EINVAL);
	}
	return copy;
}
