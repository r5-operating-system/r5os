/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Text and plain memory (linux/string.h, string_choices.h, ctype.h, kstrtox.h),
 * and numbers by chance (linux/random.h).
 */
#ifndef R5_TEXT_H
#define R5_TEXT_H


#include <r5_layer_haiku.h>


/* #pragma mark - the C library of Haiku's kernel */

int isxdigit(int c);
char* strcpy(char* to, const char* from);
/* without a difference between A and a */
int strncasecmp(const char* a, const char* b, size_t size);
int strncmp(const char* a, const char* b, size_t size);
char* strchr(const char* text, int c);
char* strrchr(const char* text, int c);
/* where it is, or the end of the text */
char* strchrnul(const char* text, int c);
size_t strnlen(const char* text, size_t size);
size_t strlcat(char* to, const char* from, size_t size);
void* memmove(void* to, const void* from, size_t size);


/* #pragma mark - text */

/* the part up to one of "ends", which becomes 0; *_text goes after it */
char* strsep(char** _text, const char* ends);
/* without the white space around it; what comes after is cut off */
char* strim(char* text);
char* kstrdup(const char* text, gfp_t flags);
/* looks only at the first "size" of the text */
char* strnstr(const char* text, const char* part, size_t size);
bool strends(const char* text, const char* end);
/* the same, apart from one end of line after either */
bool sysfs_streq(const char* a, const char* b);


/*	Takes numbers out of a text. Only the files of sysfs and debugfs ask for it,
	and nobody writes to one here: nothing in the text fits. */
static inline __attribute__((format(scanf, 2, 3))) int
sscanf(const char* text, const char* format, ...)
{
	return 0;
}


#define isascii(c)	(((unsigned char)(c)) <= 0x7f)
/* something to see, so not a space */
#define isgraph(c)	((unsigned char)(c) > ' ' && (unsigned char)(c) < 0x7f)
#define isspace(c)	((c) == ' ' || ((unsigned char)(c) >= 9 \
	&& (unsigned char)(c) <= 13))

#define str_yes_no(value)		((value) ? "yes" : "no")
#define str_read_write(value)		((value) ? "read" : "write")
#define str_on_off(value)		((value) ? "on" : "off")
#define str_enable_disable(value)	((value) ? "enable" : "disable")
#define str_enabled_disabled(value)	((value) ? "enabled" : "disabled")

static inline int
isdigit(int c)
{
	return c >= '0' && c <= '9';
}


/* where it is in the first "size", or NULL */
static inline char*
strnchr(const char* text, size_t size, int c)
{
	for (; size > 0; size--, text++) {
		if (*text == (char)c)
			return (char*)text;
		if (*text == '\0')
			break;
	}
	return NULL;
}


/* how long "start" is when the text begins with it, else 0 */
static inline size_t
str_has_prefix(const char* text, const char* start)
{
	size_t length = strlen(start);

	return strncmp(text, start, length) == 0 ? length : 0;
}


/* the number that the text begins with, and what comes after it */
static inline long
simple_strtol(const char* text, char** _end, unsigned int base)
{
	bool negative = *text == '-';
	long value = 0;

	if (negative)
		text++;
	for (;; text++) {
		unsigned int digit = isdigit(*text) ? *text - '0'
			: isxdigit(*text) ? (*text | 0x20) - 'a' + 10 : 16;

		if (digit >= base)
			break;
		value = value * base + digit;
	}
	if (_end != NULL)
		*_end = (char*)text;
	return negative ? -value : value;
}


/* what is left of "to" becomes 0; its size counts, so it is an array */
#define strscpy_pad(to, from, ...) ({ \
	char* __to = (to); \
	size_t __size = __r5_strscpy_pad_size(, ##__VA_ARGS__, sizeof(to)); \
	memset(__to, 0, __size); \
	lx_strscpy(__to, from, __size); \
})
#define __r5_strscpy_pad_size(_, size, ...)	(size)

/* text in a place of a fixed size, that may end without a 0 */
#define strtomem_pad(to, from, fill) do { \
	const char* __from = (from); \
	size_t __length = strnlen(__from, sizeof(to)); \
	memset(to, fill, sizeof(to)); \
	memcpy(to, __from, __length); \
} while (0)


static inline bool
mem_is_zero(const void* data, size_t size)
{
	const u8* bytes = data;

	while (size > 0 && bytes[size - 1] == 0)
		size--;
	return size == 0;
}


/*	The whole text has to be a number; one end of line may follow. With base 0
	the text says it: 0x is 16, 0 is 8. -EINVAL when it is none, and -ERANGE when
	it does not fit; then *_value stays as it was. */
int kstrtoull(const char* text, unsigned int base, unsigned long long* _value);
int kstrtoll(const char* text, unsigned int base, long long* _value);
int kstrtouint(const char* text, unsigned int base, unsigned int* _value);
int kstrtoint(const char* text, unsigned int base, int* _value);
int kstrtoul(const char* text, unsigned int base, unsigned long* _value);
int kstrtol(const char* text, unsigned int base, long* _value);
int kstrtou16(const char* text, unsigned int base, u16* _value);
int kstrtou8(const char* text, unsigned int base, u8* _value);
int kstrtoint_from_user(const char __user* text, size_t size, unsigned int base,
	int* _value);
int kstrtouint_from_user(const char __user* text, size_t size,
	unsigned int base, unsigned int* _value);

#define kstrtou64(text, base, _value)	kstrtoull(text, base, _value)
#define kstrtou32(text, base, _value)	kstrtouint(text, base, _value)


/* #pragma mark - memory */

/* the first byte that is something else, or NULL */
void* memchr_inv(const void* memory, int value, size_t size);
/* "count" is a number of values, not of bytes */
void memset32(u32* to, u32 value, size_t count);
void memset64(u64* to, u64 value, size_t count);
#define memset_p(to, value, count) \
	memset64((u64*)(to), (u64)(uintptr_t)(value), count)

#define kmemdup_array(from, count, size, flags) \
	kmemdup(from, size_mul(count, size), flags)

/*	One line of numbers in base 16, each of "group" bytes (1, 2, 4 or 8) and with
	a space between them. The length it has, or would have with more room.
	Linux can put the characters behind it; here that is refused. */
int hex_dump_to_buffer(const void* memory, size_t size, int row, int group,
	char* line, size_t lineSize, bool characters);

/* the same for all of it, a line for each "row" bytes, in the log */
#define DUMP_PREFIX_NONE	0
void lx_print_hex_dump(const char* level, const char* prefix, int row,
	int group, const void* memory, size_t size);
#define print_hex_dump(level, prefix, kind, row, group, memory, size, characters) \
	((void)(kind), (void)(characters), \
		lx_print_hex_dump(level, prefix, row, group, memory, size))
#define print_hex_dump_debug(prefix, kind, row, group, memory, size, characters) \
	((void)(prefix), (void)(memory), (void)(size))


/* #pragma mark - chance */

/* to spread things, not to keep a secret; also with a spinlock held */
static inline u64
get_random_u64(void)
{
	return lx_haiku_random();
}


/* fills any size */
static inline void
get_random_bytes(void* to, size_t size)
{
	u8* bytes = to;

	while (size > 0) {
		u64 value = get_random_u64();
		size_t part = size < sizeof(value) ? size : sizeof(value);

		memcpy(bytes, &value, part);
		bytes += part;
		size -= part;
	}
}


#define get_random_u32()	((u32)(get_random_u64() >> 32))


/* below "end", which is not 0 */
static inline u32
get_random_u32_below(u32 end)
{
	return (u64)get_random_u32() * end >> 32;
}


/* #pragma mark - order of bytes, and finding in what is sorted */

/* x86_64 has the least of a number first, as the cards do */
#define __LITTLE_ENDIAN		1234
#define cpu_to_le16(value)	((__force __le16)(u16)(value))
#define cpu_to_le32(value)	((__force __le32)(u32)(value))
#define cpu_to_le64(value)	((__force __le64)(u64)(value))
#define le16_to_cpu(value)	((__force u16)(__le16)(value))
#define le16_add_cpu(place, value) \
	(*(place) = cpu_to_le16(le16_to_cpu(*(place)) + (value)))
#define le32_to_cpu(value)	((__force u32)(__le32)(value))
#define le32_to_cpup(place)	le32_to_cpu(*(place))
/* a card and its firmware also have numbers with the high byte first */
#define cpu_to_be16(value)	((__force __be16)__builtin_bswap16(value))
#define cpu_to_be32(value)	((__force __be32)__builtin_bswap32(value))
#define be16_to_cpu(value)	__builtin_bswap16((__force u16)(__be16)(value))
#define be32_to_cpu(value)	__builtin_bswap32((__force u32)(__be32)(value))


/* from any address */
static inline u32
get_unaligned_le32(const void* place)
{
	u32 value;

	memcpy(&value, place, sizeof(value));
	return value;
}


#define le64_to_cpu(value)	((__force u64)(__le64)(value))

/* one that is equal, or NULL; Haiku's kernel has it */
void* bsearch(const void* key, const void* base, size_t count, size_t size,
	int (*compare)(const void* key, const void* one));


/* #pragma mark - names of 128 bits: guid_t is in r5_system.h */

/* in the bytes of a message the order is the same */
#define UUID_SIZE	16
#define import_guid(to, bytes)	((void)memcpy(to, bytes, sizeof(guid_t)))
#define export_guid(bytes, from)	((void)memcpy(bytes, from, sizeof(guid_t)))


static inline void
guid_copy(guid_t* to, const guid_t* from)
{
	*to = *from;
}


static inline bool
guid_equal(const guid_t* a, const guid_t* b)
{
	return memcmp(a, b, sizeof(*a)) == 0;
}


static inline bool
guid_is_null(const guid_t* name)
{
	return mem_is_zero(name, sizeof(*name));
}


/* a random one: version 4 of RFC 9562 */
static inline void
guid_gen(guid_t* name)
{
	u64 bits[2] = { get_random_u64(), get_random_u64() };

	memcpy(name, bits, sizeof(*name));
	name->b[7] = (name->b[7] & 0x0f) | 0x40;
	name->b[8] = (name->b[8] & 0x3f) | 0x80;
}


#endif	/* R5_TEXT_H */
