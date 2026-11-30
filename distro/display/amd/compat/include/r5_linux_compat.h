/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * The small part of the Linux kernel API that AMD Display Core (MIT) uses,
 * written for R5 in user space. Not taken from Linux: each definition is the
 * documented meaning of the name, implemented on libc. Display Core runs in
 * the accelerant (Haiku) or in the host test on the PC (Linux, glibc); both
 * are ordinary user space, so allocation is malloc and a delay is a sleep or
 * the host's delay callback.
 */
#ifndef R5_LINUX_COMPAT_H
#define R5_LINUX_COMPAT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Types */
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;
typedef uint16_t __le16;
typedef uint32_t __le32;
typedef uint64_t __le64;
typedef uint16_t __be16;
typedef uint32_t __be32;
typedef uint8_t __u8;
typedef uint16_t __u16;
typedef uint32_t __u32;
typedef unsigned long long __u64;
typedef int8_t __s8;
typedef int16_t __s16;
typedef int32_t __s32;
typedef long long __s64;
typedef unsigned int gfp_t;
typedef uint64_t dma_addr_t;
typedef uint64_t phys_addr_t;
typedef uint64_t resource_size_t;

#define GFP_KERNEL 0u
#define GFP_ATOMIC 0u
#define GFP_NOWAIT 0u
#define __GFP_ZERO 1u

#define __iomem
#define __user
#define __force
#define __packed __attribute__((packed))
#define __aligned(x) __attribute__((aligned(x)))
#define __maybe_unused __attribute__((unused))
#define __always_unused __attribute__((unused))
#define __must_check
#define __counted_by(x)
#define __counted_by_le(x)
#define __nonstring
#define __printf(a, b) __attribute__((format(printf, a, b)))
#define noinline __attribute__((noinline))
#define __always_inline inline __attribute__((always_inline))
#define fallthrough __attribute__((fallthrough))
#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)
#define EXPORT_SYMBOL(x)
#define EXPORT_SYMBOL_GPL(x)
#define READ_ONCE(x) (*(volatile __typeof__(x) *)&(x))
#define WRITE_ONCE(x, v) (*(volatile __typeof__(x) *)&(x) = (v))
#define barrier() __asm__ __volatile__("" ::: "memory")
#define mb() __sync_synchronize()
#define rmb() __sync_synchronize()
#define wmb() __sync_synchronize()

#define BITS_PER_LONG (sizeof(long) * 8)
#define BIT(n) (1UL << (n))
#define BIT_ULL(n) (1ULL << (n))
#define GENMASK(h, l) (((~0UL) << (l)) & (~0UL >> (BITS_PER_LONG - 1 - (h))))
#define GENMASK_ULL(h, l) (((~0ULL) << (l)) & (~0ULL >> (63 - (h))))
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define lower_32_bits(n) ((u32)((n) & 0xffffffff))
#define upper_32_bits(n) ((u32)(((u64)(n)) >> 32))

#define min(a, b) ({ __typeof__(a) _a = (a); __typeof__(b) _b = (b); \
	_a < _b ? _a : _b; })
#define max(a, b) ({ __typeof__(a) _a = (a); __typeof__(b) _b = (b); \
	_a > _b ? _a : _b; })
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define min3(a, b, c) min(min(a, b), c)
#define max3(a, b, c) max(max(a, b), c)
#define min_t(t, a, b) ({ t _a = (a); t _b = (b); _a < _b ? _a : _b; })
#define max_t(t, a, b) ({ t _a = (a); t _b = (b); _a > _b ? _a : _b; })
#define clamp(v, lo, hi) min(max(v, lo), hi)
#define clamp_t(t, v, lo, hi) min_t(t, max_t(t, v, lo), hi)
#define clamp_val(v, lo, hi) clamp_t(__typeof__(v), v, lo, hi)
#define swap(a, b) do { __typeof__(a) _t = (a); (a) = (b); (b) = _t; } while (0)
#define abs(x) ({ __typeof__(x) _x = (x); _x < 0 ? -_x : _x; })
#define DIV_ROUND_UP(n, d) (((n) + (d) - 1) / (d))
#define DIV_ROUND_UP_ULL(n, d) ((u64)DIV_ROUND_UP((u64)(n), (u64)(d)))
#define DIV_ROUND_CLOSEST(x, d) ({ __typeof__(x) _x = (x); \
	__typeof__(d) _d = (d); (_x + (_d / 2)) / _d; })
#define DIV_ROUND_CLOSEST_ULL(x, d) (((u64)(x) + (u64)(d) / 2) / (u64)(d))
#define roundup(x, y) ((((x) + ((y) - 1)) / (y)) * (y))
#define rounddown(x, y) ((x) - ((x) % (y)))
#define round_up(x, y) ((((x) - 1) | ((__typeof__(x))((y) - 1))) + 1)
#define round_down(x, y) ((x) & ~((__typeof__(x))((y) - 1)))
#define ALIGN(x, a) (((x) + ((a) - 1)) & ~((__typeof__(x))((a) - 1)))
#define IS_ALIGNED(x, a) (((x) & ((__typeof__(x))(a) - 1)) == 0)
#define container_of(ptr, type, member) \
	((type *)((char *)(ptr) - offsetof(type, member)))
#define struct_size(p, member, n) (sizeof(*(p)) + sizeof(*(p)->member) * (n))
#define flex_array_size(p, member, n) (sizeof(*(p)->member) * (n))
#define sizeof_field(t, m) sizeof(((t *)0)->m)
#define FIELD_SIZEOF(t, m) sizeof_field(t, m)
#define BUILD_BUG_ON(c) ((void)sizeof(char[1 - 2 * !!(c)]))
#define static_assert(c, ...) _Static_assert(c, "" __VA_ARGS__)
#define IS_ENABLED(x) 0
#define U8_MAX 0xff
#define U16_MAX 0xffff
#define U32_MAX 0xffffffffu
#define U64_MAX 0xffffffffffffffffull
#define S32_MAX INT32_MAX
#define S64_MAX INT64_MAX

static inline u64 div_u64(u64 n, u32 d) { return n / d; }
static inline s64 div_s64(s64 n, s32 d) { return n / d; }
static inline u64 div64_u64(u64 n, u64 d) { return n / d; }
static inline s64 div64_s64(s64 n, s64 d) { return n / d; }
static inline u64 div_u64_rem(u64 n, u32 d, u32 *r) { *r = n % d; return n / d; }
static inline u64 div64_u64_rem(u64 n, u64 d, u64 *r) { *r = n % d; return n / d; }
#define do_div(n, base) ({ u32 _r = (u32)((n) % (base)); (n) /= (base); _r; })
static inline int fls(unsigned int x) { return x ? 32 - __builtin_clz(x) : 0; }
static inline int fls64(u64 x) { return x ? 64 - __builtin_clzll(x) : 0; }
#include <strings.h>
static inline unsigned long __ffs(unsigned long x) { return __builtin_ctzl(x); }
static inline int ilog2(u64 n) { return fls64(n) - 1; }
static inline int hweight32(u32 x) { return __builtin_popcount(x); }
static inline int hweight8(u8 x) { return __builtin_popcount(x); }
static inline bool is_power_of_2(unsigned long n) { return n && !(n & (n - 1)); }
static inline unsigned long roundup_pow_of_two(unsigned long n)
	{ return n <= 1 ? 1 : 1UL << (BITS_PER_LONG - __builtin_clzl(n - 1)); }
static inline unsigned long int_sqrt(unsigned long x)
{
	unsigned long r = 0, b = 1UL << (BITS_PER_LONG - 2);
	while (b > x) b >>= 2;
	while (b) {
		if (x >= r + b) { x -= r + b; r = (r >> 1) + b; } else r >>= 1;
		b >>= 2;
	}
	return r;
}
static inline u64 mul_u64_u32_div(u64 a, u32 m, u32 d)
	{ return (u64)(((unsigned __int128)a * m) / d); }

/* Byte order (little-endian CPUs only: x86_64, aarch64, riscv64) */
#define __LITTLE_ENDIAN 1234
#define le16_to_cpu(x) ((u16)(x))
#define le32_to_cpu(x) ((u32)(x))
#define le64_to_cpu(x) ((u64)(x))
#define cpu_to_le16(x) ((u16)(x))
#define cpu_to_le32(x) ((u32)(x))
#define cpu_to_le64(x) ((u64)(x))
#define be16_to_cpu(x) __builtin_bswap16(x)
#define be32_to_cpu(x) __builtin_bswap32(x)
#define cpu_to_be16(x) __builtin_bswap16(x)
#define cpu_to_be32(x) __builtin_bswap32(x)
static inline void le16_add_cpu(__le16 *v, u16 a) { *v = *v + a; }
static inline void le32_add_cpu(__le32 *v, u32 a) { *v = *v + a; }
#define swab16(x) __builtin_bswap16(x)
#define swab32(x) __builtin_bswap32(x)

/* Errors */
#include <errno.h>
#define ENOTSUPP 524
#define MAX_ERRNO 4095
#define IS_ERR_VALUE(x) ((unsigned long)(void *)(x) >= (unsigned long)-MAX_ERRNO)
static inline void *ERR_PTR(long e) { return (void *)e; }
static inline long PTR_ERR(const void *p) { return (long)p; }
static inline bool IS_ERR(const void *p) { return IS_ERR_VALUE((unsigned long)p); }
static inline bool IS_ERR_OR_NULL(const void *p) { return !p || IS_ERR(p); }

/* Memory */
static inline void *kmalloc(size_t n, gfp_t f) { (void)f; return malloc(n ? n : 1); }
static inline void *kzalloc(size_t n, gfp_t f) { (void)f; return calloc(1, n ? n : 1); }
static inline void *kcalloc(size_t c, size_t n, gfp_t f)
	{ (void)f; return calloc(c ? c : 1, n ? n : 1); }
static inline void *kmalloc_array(size_t c, size_t n, gfp_t f)
	{ (void)f; return malloc((c * n) ? c * n : 1); }
static inline void *krealloc(void *p, size_t n, gfp_t f) { (void)f; return realloc(p, n); }
static inline void *krealloc_array(void *p, size_t c, size_t n, gfp_t f)
	{ (void)f; return realloc(p, c * n); }
static inline void kfree(const void *p) { free((void *)p); }
static inline void *kmemdup(const void *s, size_t n, gfp_t f)
	{ void *p = kmalloc(n, f); if (p) memcpy(p, s, n); return p; }
#define kvzalloc kzalloc
#define kvmalloc kmalloc
#define kvcalloc kcalloc
#define kvmalloc_array kmalloc_array
#define kvfree kfree
#define vzalloc(n) kzalloc(n, 0)
#define vmalloc(n) kmalloc(n, 0)
#define vfree kfree
#define kfree_sensitive kfree
static inline char *kstrdup(const char *s, gfp_t f) { (void)f; return s ? strdup(s) : NULL; }

#define kzalloc_obj(x, ...) kzalloc(sizeof(x), GFP_KERNEL)
#define kmalloc_obj(x, ...) kmalloc(sizeof(x), GFP_KERNEL)
#define kvzalloc_obj kzalloc_obj
#define kvmalloc_obj kmalloc_obj
#define kzalloc_objs(x, n, ...) kcalloc(n, sizeof(x), GFP_KERNEL)
#define kmalloc_objs(x, n, ...) kmalloc_array(n, sizeof(x), GFP_KERNEL)
#define kvzalloc_objs kzalloc_objs
#define kvmalloc_objs kmalloc_objs

/* Printing. The R5 display layer routes these to the host's log. */
void r5_dc_log(int level, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#define R5_LOG_ERROR 0
#define R5_LOG_WARN 1
#define R5_LOG_INFO 2
#define R5_LOG_DEBUG 3
#define pr_err(fmt, ...) r5_dc_log(R5_LOG_ERROR, fmt, ##__VA_ARGS__)
#define pr_warn(fmt, ...) r5_dc_log(R5_LOG_WARN, fmt, ##__VA_ARGS__)
#define pr_info(fmt, ...) r5_dc_log(R5_LOG_INFO, fmt, ##__VA_ARGS__)
#define pr_debug(fmt, ...) r5_dc_log(R5_LOG_DEBUG, fmt, ##__VA_ARGS__)
#define pr_err_once pr_err
#define pr_warn_once pr_warn
#define pr_info_once pr_info
#define printk(fmt, ...) r5_dc_log(R5_LOG_INFO, fmt, ##__VA_ARGS__)
#define KERN_ERR ""
#define KERN_WARNING ""
#define KERN_INFO ""
#define KERN_DEBUG ""
#define KERN_CONT ""

int r5_dc_warn(bool cond, const char *file, int line, const char *expr);
#define WARN_ON(c) r5_dc_warn(!!(c), __FILE__, __LINE__, #c)
#define WARN_ON_ONCE(c) WARN_ON(c)
#define WARN(c, fmt, ...) ({ int _c = !!(c); \
	if (_c) r5_dc_log(R5_LOG_WARN, fmt, ##__VA_ARGS__); _c; })
#define WARN_ONCE WARN
#define BUG_ON(c) do { if (c) { r5_dc_warn(1, __FILE__, __LINE__, #c); abort(); } } while (0)
#define BUG() BUG_ON(1)

/* Time and delays: implemented by the R5 display layer on the host's clock */
void udelay(unsigned long us);
void ndelay(unsigned long ns);
void msleep(unsigned int ms);
void usleep_range(unsigned long min, unsigned long max);
#define TASK_UNINTERRUPTIBLE 0
#define usleep_range_state(a, b, s) usleep_range(a, b)
static inline void fsleep(unsigned long us) { udelay(us); }
static inline void mdelay(unsigned long ms) { udelay(ms * 1000); }
u64 ktime_get_raw_ns(void);
u64 ktime_get_ns(void);
#define ktime_get() ktime_get_ns()
#define ktime_to_ns(t) (t)
#define ktime_sub(a, b) ((a) - (b))
#define ktime_us_delta(a, b) (((a) - (b)) / 1000)
typedef s64 ktime_t;
#define NSEC_PER_SEC 1000000000L
#define NSEC_PER_MSEC 1000000L
#define NSEC_PER_USEC 1000L
#define USEC_PER_SEC 1000000L
#define MSEC_PER_SEC 1000L
#define jiffies (ktime_get_ns() / 1000000)
#define msecs_to_jiffies(m) (m)
#define jiffies_to_msecs(j) (j)
#define time_after(a, b) ((long)((b) - (a)) < 0)
#define time_before(a, b) time_after(b, a)

/* Reference count (single-threaded use in Display Core) */
struct kref { int refcount; };
static inline void kref_init(struct kref *k) { k->refcount = 1; }
static inline void kref_get(struct kref *k) { k->refcount++; }
static inline int kref_put(struct kref *k, void (*release)(struct kref *))
	{ if (--k->refcount == 0) { release(k); return 1; } return 0; }
static inline unsigned int kref_read(const struct kref *k) { return k->refcount; }

/* Locks: Display Core is called under the caller's own lock */
struct mutex { int unused; };
#define mutex_init(m) ((void)(m))
#define mutex_lock(m) ((void)(m))
#define mutex_unlock(m) ((void)(m))
#define mutex_destroy(m) ((void)(m))
typedef struct { int unused; } spinlock_t;
#define spin_lock_init(l) ((void)(l))
#define spin_lock(l) ((void)(l))
#define spin_unlock(l) ((void)(l))
#define spin_lock_irqsave(l, f) ((void)(l), (void)(f))
#define spin_unlock_irqrestore(l, f) ((void)(l), (void)(f))
#define might_sleep() do {} while (0)
#define in_interrupt() 0
#define lockdep_assert_held(l) do {} while (0)

/* Strings */
#define strscpy(d, s, n) ({ strncpy(d, s, (n) - 1); (d)[(n) - 1] = 0; (ssize_t)strlen(d); })
#define strscpy_pad strscpy
#if !defined(__HAIKU__)	/* Haiku's libroot has strlcpy */
static inline size_t strlcpy(char *d, const char *s, size_t n)
	{ size_t l = strlen(s); if (n) { size_t c = l >= n ? n - 1 : l;
	memcpy(d, s, c); d[c] = 0; } return l; }
#endif
int scnprintf(char *buf, size_t size, const char *fmt, ...);
int vscnprintf(char *buf, size_t size, const char *fmt, va_list args);

static inline const char *str_yes_no(bool v) { return v ? "yes" : "no"; }
static inline const char *str_on_off(bool v) { return v ? "on" : "off"; }
static inline const char *str_enabled_disabled(bool v)
	{ return v ? "enabled" : "disabled"; }

/* Bit maps */
static inline void set_bit(int nr, volatile unsigned long *a)
	{ a[nr / BITS_PER_LONG] |= 1UL << (nr % BITS_PER_LONG); }
static inline void clear_bit(int nr, volatile unsigned long *a)
	{ a[nr / BITS_PER_LONG] &= ~(1UL << (nr % BITS_PER_LONG)); }
static inline int test_bit(int nr, const volatile unsigned long *a)
	{ return (a[nr / BITS_PER_LONG] >> (nr % BITS_PER_LONG)) & 1; }
#define __set_bit set_bit
#define __clear_bit clear_bit

/* Floating point: user space needs no kernel FPU section */
#define kernel_fpu_begin() do {} while (0)
#define kernel_fpu_end() do {} while (0)
#define DC_FP_START() do {} while (0)
#define DC_FP_END() do {} while (0)
#define dc_assert_fp_enabled() do {} while (0)
#define dc_fpu_begin(f, l) do {} while (0)
#define dc_fpu_end(f, l) do {} while (0)

/* The kernel has no <float.h>; Display Core defines its own DBL_EPSILON
 * (dml1_frl_cap_chk.c). Haiku's C library headers pull <float.h> in. */
#undef DBL_EPSILON

#ifdef __cplusplus
}
#endif

#endif /* R5_LINUX_COMPAT_H */
