/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Copies from and to the memory of the program that calls the driver: what
 * driver files expect of linux/uaccess.h and the copies of linux/string.h.
 *
 * Every address is checked over its whole length, so an address of the kernel
 * is refused and there is no way to switch that off. R5's shell has copied
 * and checked a job before the driver sees it, and does not come through here.
 */
#ifndef R5_USER_H
#define R5_USER_H


bool lx_access_ok(const void __user* address, unsigned long size);
/* these give how many bytes were not copied: all or none */
unsigned long copy_from_user(void* to, const void __user* from,
	unsigned long size);
unsigned long copy_to_user(void __user* to, const void* from,
	unsigned long size);
unsigned long clear_user(void __user* to, unsigned long size);
/* leaves "to" as it was when it fails */
bool lx_copy_from_user_or_keep(void* to, const void __user* from,
	unsigned long size);

long strncpy_from_user(char* to, const char __user* from, long size);
/* 1 when all of it is zero, 0 when not, or -EFAULT */
int check_zeroed_user(const void __user* from, size_t size);
/* a struct that may be older or newer than the driver's */
int copy_struct_from_user(void* to, size_t size, const void __user* from,
	size_t user_size);

void* memdup_user(const void __user* from, size_t size);
/* with a zero after it */
void* memdup_user_nul(const void __user* from, size_t size);
char* strndup_user(const char __user* from, long size);

#define vmemdup_user(from, size)	memdup_user(from, size)
#define memdup_array_user(from, count, size) \
	memdup_user(from, size_mul(count, size))
#define vmemdup_array_user(from, count, size) \
	memdup_user(from, size_mul(count, size))

#define u64_to_user_ptr(address)	((void __user*)(uintptr_t)(address))
#define access_ok(address, size)	lx_access_ok(address, size)
#define __copy_from_user(to, from, size)	copy_from_user(to, from, size)
#define __copy_to_user(to, from, size)		copy_to_user(to, from, size)

/*	A caller that may not wait for a page says so with these, and has another
	way for when nothing was copied. It may hold the lock that the page needs,
	so here it always goes that other way. */
#define __copy_from_user_inatomic(to, from, size) \
	((void)(to), (void)(from), (unsigned long)(size))
#define __copy_from_user_inatomic_nontemporal(to, from, size) \
	__copy_from_user_inatomic(to, from, size)
#define copy_from_user_inatomic_nontemporal(to, from, size) \
	__copy_from_user_inatomic(to, from, size)
#define __copy_to_user_inatomic(to, from, size) \
	((void)(to), (void)(from), (unsigned long)(size))
#define pagefault_disable()	do { } while (0)
#define pagefault_enable()	do { } while (0)

#define get_user(value, pointer) ({ \
	__auto_type __from = (pointer); \
	__typeof__(({ __auto_type __value = *__from; __value; })) __got; \
	int __error = copy_from_user(&__got, __from, sizeof(__got)) != 0 \
		? -EFAULT : 0; \
	(value) = (__typeof__(value))__got; \
	__error; \
})
#define put_user(value, pointer) ({ \
	__typeof__(*(pointer)) __put = (value); \
	copy_to_user(pointer, &__put, sizeof(__put)) != 0 ? -EFAULT : 0; \
})
#define __get_user(value, pointer)	get_user(value, pointer)
#define __put_user(value, pointer)	put_user(value, pointer)

#define user_access_begin(address, size)	access_ok(address, size)
#define user_access_end()			do { } while (0)
#define user_read_access_begin(address, size)	access_ok(address, size)
#define user_read_access_end()			do { } while (0)
#define user_write_access_begin(address, size)	access_ok(address, size)
#define user_write_access_end()			do { } while (0)
#define unsafe_get_user(value, pointer, label) \
	do { if (get_user(value, pointer) != 0) goto label; } while (0)
#define unsafe_put_user(value, pointer, label) \
	do { if (put_user(value, pointer) != 0) goto label; } while (0)

/*	The memory of a program as a buffer of the card needs CONFIG_MMU_NOTIFIER
	and CONFIG_HMM_MIRROR, and the layer sets neither: Haiku does not tell a
	driver when a mapping goes. The drivers then answer that they cannot. */


#endif	/* R5_USER_H */
