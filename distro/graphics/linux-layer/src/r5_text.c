/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Text and plain memory; see r5_text.h.
 */


#include <r5_linux.h>


/* #pragma mark - text */


char*
strsep(char** _text, const char* ends)
{
	char* start = *_text;
	char* at;

	if (start == NULL)
		return NULL;
	for (at = start; *at != 0; at++) {
		if (strchr(ends, *at) != NULL) {
			*at = 0;
			*_text = at + 1;
			return start;
		}
	}
	*_text = NULL;
	return start;
}


char*
strim(char* text)
{
	size_t size = strlen(text);

	while (size > 0 && isspace(text[size - 1]))
		size--;
	text[size] = 0;
	while (isspace(*text))
		text++;
	return text;
}


char*
strnstr(const char* text, const char* part, size_t size)
{
	size_t length = strlen(part);

	size = strnlen(text, size);
	for (; size >= length; size--, text++) {
		if (memcmp(text, part, length) == 0)
			return (char*)text;
	}
	return NULL;
}


bool
strends(const char* text, const char* end)
{
	size_t length = strlen(text);
	size_t part = strlen(end);

	return length >= part && memcmp(text + length - part, end, part) == 0;
}


bool
sysfs_streq(const char* a, const char* b)
{
	while (*a != 0 && *a == *b) {
		a++;
		b++;
	}
	if (*a == '\n' && a[1] == 0)
		a++;
	if (*b == '\n' && b[1] == 0)
		b++;
	return a[0] == 0 && b[0] == 0;
}


char*
kstrdup(const char* text, gfp_t flags)
{
	return text != NULL ? kmemdup(text, strlen(text) + 1, flags) : NULL;
}


/* #pragma mark - numbers */


static int
digit(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	/* small letters */
	c |= 0x20;
	return c >= 'a' && c <= 'z' ? c - 'a' + 10 : 36;
}


int
kstrtoull(const char* text, unsigned int base, unsigned long long* _value)
{
	unsigned long long value = 0;

	if (*text == '+')
		text++;
	if ((base == 0 || base == 16) && text[0] == '0' && (text[1] | 0x20) == 'x'
		&& digit(text[2]) < 16) {
		text += 2;
		base = 16;
	} else if (base == 0)
		base = *text == '0' ? 8 : 10;

	if (digit(*text) >= base)
		return -EINVAL;
	for (; digit(*text) < base; text++) {
		if (check_mul_overflow(value, (unsigned long long)base, &value)
			|| check_add_overflow(value, (unsigned long long)digit(*text),
				&value)) {
			return -ERANGE;
		}
	}
	if (*text == '\n')
		text++;
	if (*text != 0)
		return -EINVAL;
	*_value = value;
	return 0;
}


int
kstrtoll(const char* text, unsigned int base, long long* _value)
{
	bool negative = *text == '-';
	unsigned long long value;
	int error;

	/* not "-+1" */
	if (negative && text[1] == '+')
		return -EINVAL;
	error = kstrtoull(text + negative, base, &value);
	if (error != 0)
		return error;
	if (value > (unsigned long long)LLONG_MAX + negative)
		return -ERANGE;
	*_value = negative ? -value : value;
	return 0;
}


#define DEFINE_KSTRTO(name, type, wide, get) \
	int \
	name(const char* text, unsigned int base, type* _value) \
	{ \
		wide value; \
		int error = get(text, base, &value); \
		if (error != 0) \
			return error; \
		if (value != (type)value) \
			return -ERANGE; \
		*_value = value; \
		return 0; \
	}

DEFINE_KSTRTO(kstrtoul, unsigned long, unsigned long long, kstrtoull)
DEFINE_KSTRTO(kstrtol, long, long long, kstrtoll)
DEFINE_KSTRTO(kstrtouint, unsigned int, unsigned long long, kstrtoull)
DEFINE_KSTRTO(kstrtoint, int, long long, kstrtoll)
DEFINE_KSTRTO(kstrtou16, u16, unsigned long long, kstrtoull)
DEFINE_KSTRTO(kstrtou8, u8, unsigned long long, kstrtoull)


/*	The text goes to "copy"; there is place in it for a sign, 32 digits in base 2,
	the end of the line and the 0. */
static int
copy_number(char* copy, size_t room, const char __user* text, size_t size)
{
	size = min(size, room - 1);
	if (copy_from_user(copy, text, size) != 0)
		return -EFAULT;
	copy[size] = 0;
	return 0;
}


int
kstrtoint_from_user(const char __user* text, size_t size, unsigned int base,
	int* _value)
{
	char copy[36];
	int error = copy_number(copy, sizeof(copy), text, size);

	return error != 0 ? error : kstrtoint(copy, base, _value);
}


int
kstrtouint_from_user(const char __user* text, size_t size, unsigned int base,
	unsigned int* _value)
{
	char copy[36];
	int error = copy_number(copy, sizeof(copy), text, size);

	return error != 0 ? error : kstrtouint(copy, base, _value);
}


/* #pragma mark - memory */


void*
memchr_inv(const void* memory, int value, size_t size)
{
	const u8* at = memory;

	for (; size > 0; size--, at++) {
		if (*at != (u8)value)
			return (void*)at;
	}
	return NULL;
}


void
memset32(u32* to, u32 value, size_t count)
{
	while (count-- > 0)
		*to++ = value;
}


void
memset64(u64* to, u64 value, size_t count)
{
	while (count-- > 0)
		*to++ = value;
}


int
hex_dump_to_buffer(const void* memory, size_t size, int row, int group,
	char* line, size_t lineSize, bool characters)
{
	const u8* from = memory;
	size_t length = 0;
	size_t at;

	WARN_ON_ONCE(characters);
	if (lineSize > 0)
		line[0] = 0;
	size = min(size, (size_t)(row == 32 ? 32 : 16));
	if (!is_power_of_2(group) || group > 8 || size % group != 0)
		group = 1;

	for (at = 0; at < size; at += group) {
		size_t room = length < lineSize ? lineSize - length : 0;
		u64 value = 0;

		memcpy(&value, from + at, group);
		length += snprintf(room > 0 ? line + length : NULL, room, "%s%0*llx",
			at > 0 ? " " : "", group * 2, value);
	}
	return length;
}


void
lx_print_hex_dump(const char* level, const char* prefix, int row, int group,
	const void* memory, size_t size)
{
	/* two digits and a space for each of at most 32 bytes */
	char line[32 * 3 + 1];
	size_t step = row == 32 ? 32 : 16;
	size_t at;

	for (at = 0; at < size; at += step) {
		hex_dump_to_buffer((const u8*)memory + at, min(step, size - at), step,
			group, line, sizeof(line), false);
		printk("%s%s%s\n", level, prefix, line);
	}
}
