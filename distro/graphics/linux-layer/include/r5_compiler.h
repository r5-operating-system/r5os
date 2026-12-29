/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The compiler, for r5_linux.h: attributes, options and barriers.
 */
#ifndef R5_COMPILER_H
#define R5_COMPILER_H


/* #pragma mark - compiler */

#define __always_inline	inline __attribute__((__always_inline__))
#define noinline	__attribute__((__noinline__))
#define noinline_for_stack	noinline
#define __must_check	__attribute__((__warn_unused_result__))
#define __printf(a, b)	__attribute__((__format__(__printf__, a, b)))
#define __scanf(a, b)	__attribute__((__format__(__scanf__, a, b)))
#define __packed	__attribute__((__packed__))
#define __aligned(x)	__attribute__((__aligned__(x)))
#define __maybe_unused	__attribute__((__unused__))
#define __always_unused	__maybe_unused
#define __used		__attribute__((__used__))
#define __noreturn	__attribute__((__noreturn__))
#define __pure		__attribute__((__pure__))
#define __malloc	__attribute__((__malloc__))
#define __section(s)	__attribute__((__section__(s)))
#define __cleanup(f)	__attribute__((__cleanup__(f)))
#define fallthrough	__attribute__((__fallthrough__))
#define __counted_by(m)
#define __user
#define __kernel
#define __iomem
#define __percpu
#define __rcu
#define __force
#define __bitwise
#define __acquires(x)
#define __releases(x)
#define __must_hold(x)
/* bytes, not a text that ends with 0 */
#define __nonstring	__attribute__((nonstring))
#define __deprecated
#define __r5_pragma(...)	_Pragma(#__VA_ARGS__)
#define __diag_push()	__r5_pragma(GCC diagnostic push)
#define __diag_pop()	__r5_pragma(GCC diagnostic pop)
#define __diag_ignore_all(warning, why)	__r5_pragma(GCC diagnostic ignored warning)
/* an array without a size where the language has no place for one */
#define DECLARE_FLEX_ARRAY(type, name) \
	struct { \
		struct { } __before_##name; \
		type name[]; \
	}
#define __init
#define __exit
#define __read_mostly
#define EXPORT_SYMBOL(x)
#define EXPORT_SYMBOL_GPL(x)
#define MODULE_LICENSE(x)
#define MODULE_AUTHOR(x)
#define MODULE_DESCRIPTION(x)
#define MODULE_FIRMWARE(x)
#define MODULE_IMPORT_NS(x)
#define MODULE_DEVICE_TABLE(bus, table)
#define MODULE_PARM_DESC(name, text)
/* a setting keeps the value that the driver gives it */
#define module_param(name, type, perm)
#define module_param_unsafe(name, type, perm)
#define module_param_named(name, variable, type, perm)
#define module_param_named_unsafe(name, variable, type, perm)
#define module_param_string(name, variable, size, perm)
#define module_param_cb(name, operations, variable, perm)
#define module_param_cb_unsafe(name, operations, variable, perm)
/*	What a file does first and last. Nobody calls it by itself: R5's shell calls
	lx_module_<function>(), in the order that it needs. */
#define module_init(function) \
	int lx_module_##function(void); \
	int lx_module_##function(void) { return function(); }
#define module_exit(function) \
	void lx_module_##function(void); \
	void lx_module_##function(void) { function(); }
#define subsys_initcall(function)	module_init(function)
#define THIS_MODULE	((struct module*)NULL)
/* the build of a driver says its name */
#ifndef KBUILD_MODNAME
#	define KBUILD_MODNAME	"driver"
#endif

/*	1 when the option is defined as 1, and 0 when it is not defined: an option
	that is 1 makes two arguments of the one, and moves the 1 to second place */
#define IS_ENABLED(option)	__r5_enabled(option)
/* there is one add-on, so what is enabled can be reached */
#define IS_REACHABLE(option)	IS_ENABLED(option)
/* nothing is a module of its own */
#define IS_BUILTIN(option)	IS_ENABLED(option)
#define IS_MODULE(option)	0
/* the pointer, or NULL when the option is off */
#define PTR_IF(condition, pointer)	((condition) ? (pointer) : NULL)
#define __r5_enabled(value)	__r5_enabled_value(__r5_shift_##value)
#define __r5_enabled_value(shift)	__r5_second(shift 1, 0)
#define __r5_second(first, second, ...)	second
#define __r5_shift_1	0,

/* the address of the code that called this function, for a message */
#define _RET_IP_	((unsigned long)__builtin_return_address(0))
/* the address of the code that asks */
#define _THIS_IP_	({ __label__ here; here: (unsigned long)&&here; })

#define likely(x)	__builtin_expect(!!(x), 1)
#define unlikely(x)	__builtin_expect(!!(x), 0)
#define barrier()	__asm__ volatile("" ::: "memory")

#ifdef __SANITIZE_THREAD__
/* the race checker of the tests does not know volatile */
#define READ_ONCE(x)	__atomic_load_n(&(x), __ATOMIC_ACQUIRE)
#define WRITE_ONCE(x, value)	__atomic_store_n(&(x), (value), __ATOMIC_RELEASE)
#else
#define READ_ONCE(x)	(*(const volatile __typeof__(x)*)&(x))
#define WRITE_ONCE(x, value) \
	do { *(volatile __typeof__(x)*)&(x) = (value); } while (0)
#endif
/* the type of an expression without const and volatile */
#define __unqual_scalar_typeof(x)	__typeof__(((void)0, (x)))

#define __stringify_1(x...)	#x
#define __stringify(x...)	__stringify_1(x)
#define R5_PASTE_1(a, b)	a##b
#define R5_PASTE(a, b)		R5_PASTE_1(a, b)
#define __UNIQUE_ID(prefix)	R5_PASTE(__unique_##prefix, __COUNTER__)

/* also for what is only known after the compiler simplified it */
#define __r5_build_bug(name, condition, text) \
	do { \
		extern void name(void) __attribute__((error(text))); \
		if (condition) \
			name(); \
	} while (0)
#define BUILD_BUG_ON_MSG(condition, text) \
	__r5_build_bug(__UNIQUE_ID(build_bug), condition, text)
#define BUILD_BUG_ON(condition) \
	BUILD_BUG_ON_MSG(condition, "not true: " #condition)
#define __r5_static_assert(condition, text, ...) \
	_Static_assert(condition, text)
#define static_assert(condition, ...) \
	__r5_static_assert(condition, ##__VA_ARGS__, #condition)
#define BUILD_BUG_ON_NOT_POWER_OF_2(n) \
	BUILD_BUG_ON((n) == 0 || ((n) & ((n) - 1)) != 0)
/* checks that it is C, and does nothing */
#define BUILD_BUG_ON_INVALID(e)	((void)(sizeof((long)(e))))
#define BUILD_BUG_ON_ZERO(e)	((int)sizeof(struct { int : -!!(e); }))


#endif	/* R5_COMPILER_H */
