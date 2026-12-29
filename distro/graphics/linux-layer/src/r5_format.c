/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * snprintf() and vsnprintf() for the files of a driver. They write things that
 * Haiku's do not know: a %p with letters behind it is an error, some bytes, or
 * a whole message with its own values. Everything else goes to Haiku's, one
 * value at a time.
 */


#include <lx/haiku.h>

/* from here on these names are Haiku's own */
#undef snprintf
#undef vsnprintf


struct output {
	char* buffer;
	size_t size;
	/* what there would be with enough room */
	size_t length;
};


struct conversion {
	bool left;
	bool plus;
	bool space;
	bool alternate;
	bool zero;
	int width;
	/* -1: not given */
	int precision;
	/* 'H' is hh and 'q' is ll */
	char size;
	char type;
};


static __printf(2, 3) void
add(struct output* out, const char* format, ...)
{
	size_t left = out->length < out->size ? out->size - out->length : 0;
	va_list args;
	int length;

	va_start(args, format);
	length = vsnprintf(left != 0 ? out->buffer + out->length : NULL, left,
		format, args);
	va_end(args);
	if (length > 0)
		out->length += length;
}


static void
add_character(struct output* out, char character)
{
	if (out->length + 1 < out->size)
		out->buffer[out->length] = character;
	out->length++;
}


static bool
is_letter_or_digit(char character)
{
	return (character >= '0' && character <= '9')
		|| (character >= 'a' && character <= 'z')
		|| (character >= 'A' && character <= 'Z');
}


/* #pragma mark - what stands behind %p */


/* %*ph: at most 64 bytes in hexadecimal */
static void
add_bytes(struct output* out, const unsigned char* bytes, int count, char how)
{
	char between = how == 'C' ? ':' : how == 'D' ? '-' : ' ';
	int i;

	for (i = 0; i < clamp(count, 1, 64); i++) {
		if (i > 0 && how != 'N')
			add_character(out, between);
		add(out, "%02x", bytes[i]);
	}
}


/* %*pE: text that a device gave, so it can hold anything */
static void
add_escaped(struct output* out, const unsigned char* text, int count)
{
	int i;

	for (i = 0; i < count; i++) {
		if (text[i] >= ' ' && text[i] < 0x7f && text[i] != '\\')
			add_character(out, text[i]);
		else
			add(out, "\\x%02x", text[i]);
	}
}


/* %p4cc: the four letters of a picture format */
static void
add_picture_format(struct output* out, u32 format)
{
	/* the highest bit says that the bytes are the other way round */
	u32 letters = format & ~BIT(31);
	int i;

	for (i = 0; i < 4; i++) {
		char letter = letters >> (i * 8);

		add_character(out, letter >= ' ' && letter < 0x7f ? letter : '.');
	}
	add(out, " %s-endian (0x%08x)", format != letters ? "big" : "little",
		format);
}


static void format_text(struct output* out, const char* format, va_list* args);


/*	"letters" is what follows the p. What is not known here is written as an
	address, as Haiku does, but without the letters. */
static void
add_pointer(struct output* out, const struct conversion* how,
	const char* letters, const void* pointer)
{
	/* the width counts the bytes of the first two */
	if (letters[0] == 'h' && !ZERO_OR_NULL_PTR(pointer)) {
		add_bytes(out, pointer, how->width, letters[1]);
	} else if (letters[0] == 'E' && !ZERO_OR_NULL_PTR(pointer)) {
		add_escaped(out, pointer, how->width);
	} else if (letters[0] == 'e' && IS_ERR(pointer)) {
		add(out, "%ld", PTR_ERR(pointer));
	} else if (letters[0] == 'V' && pointer != NULL) {
		const struct va_format* message = pointer;
		va_list args;

		va_copy(args, *message->va);
		format_text(out, message->fmt, &args);
		va_end(args);
	} else if (letters[0] == '4' && letters[1] == 'c' && pointer != NULL) {
		add_picture_format(out, *(const u32*)pointer);
	} else if (letters[0] == 'a' && pointer != NULL) {
		/* a physical address or one of a card, given by its place */
		add(out, "0x%016llx", *(const unsigned long long*)pointer);
	} else if ((letters[0] == 'R' || letters[0] == 'r') && pointer != NULL) {
		const struct resource* range = pointer;

		add(out, "[0x%08llx-0x%08llx]", (unsigned long long)range->start,
			(unsigned long long)range->end);
	} else
		add(out, "%p", pointer);
}


/* #pragma mark - the rest */


static const char*
read_conversion(const char* at, struct conversion* how, va_list* args)
{
	memset(how, 0, sizeof(*how));
	how->precision = -1;
	for (;; at++) {
		if (*at == '-')
			how->left = true;
		else if (*at == '+')
			how->plus = true;
		else if (*at == ' ')
			how->space = true;
		else if (*at == '#')
			how->alternate = true;
		else if (*at == '0')
			how->zero = true;
		else
			break;
	}

	if (*at == '*') {
		how->width = va_arg(*args, int);
		if (how->width < 0) {
			how->left = true;
			how->width = -how->width;
		}
		at++;
	} else {
		while (*at >= '0' && *at <= '9')
			how->width = how->width * 10 + *at++ - '0';
	}
	if (*at == '.') {
		at++;
		how->precision = 0;
		if (*at == '*') {
			how->precision = va_arg(*args, int);
			at++;
		} else {
			while (*at >= '0' && *at <= '9')
				how->precision = how->precision * 10 + *at++ - '0';
		}
	}

	if (at[0] == 'h' && at[1] == 'h') {
		how->size = 'H';
		at += 2;
	} else if ((at[0] == 'l' && at[1] == 'l') || *at == 'L' || *at == 'q') {
		how->size = 'q';
		at += *at == 'l' ? 2 : 1;
	} else if (*at == 'h' || *at == 'l' || *at == 'z' || *at == 't'
		|| *at == 'j') {
		how->size = *at++;
	}
	how->type = *at;
	return at;
}


/* the same conversion for Haiku's, with the numbers filled in */
static void
write_conversion(char* to, size_t size, const struct conversion* how,
	const char* type)
{
	int length = snprintf(to, size, "%%%s%s%s%s%s", how->left ? "-" : "",
		how->plus ? "+" : "", how->space ? " " : "", how->alternate ? "#" : "",
		how->zero ? "0" : "");

	if (how->width != 0)
		length += snprintf(to + length, size - length, "%d", how->width);
	if (how->precision >= 0)
		length += snprintf(to + length, size - length, ".%d", how->precision);
	snprintf(to + length, size - length, "%s", type);
}


static long long
signed_value(const struct conversion* how, va_list* args)
{
	switch (how->size) {
		case 'H':
			return (signed char)va_arg(*args, int);
		case 'h':
			return (short)va_arg(*args, int);
		case 'l':
		case 'z':
		case 't':
			return va_arg(*args, long);
		case 'q':
		case 'j':
			return va_arg(*args, long long);
		default:
			return va_arg(*args, int);
	}
}


static unsigned long long
unsigned_value(const struct conversion* how, va_list* args)
{
	switch (how->size) {
		case 'H':
			return (unsigned char)va_arg(*args, int);
		case 'h':
			return (unsigned short)va_arg(*args, int);
		case 'l':
		case 'z':
		case 't':
			return va_arg(*args, unsigned long);
		case 'q':
		case 'j':
			return va_arg(*args, unsigned long long);
		default:
			return va_arg(*args, unsigned int);
	}
}


/* the format that these get was made here, so the compiler cannot check it */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
#pragma GCC diagnostic ignored "-Wformat-security"


static void
format_text(struct output* out, const char* format, va_list* args)
{
	const char* at;

	for (at = format; *at != '\0'; at++) {
		struct conversion how;
		char one[48];
		char type[4] = "ll?";

		if (*at != '%') {
			add_character(out, *at);
			continue;
		}
		at = read_conversion(at + 1, &how, args);
		switch (how.type) {
			case '%':
				add_character(out, '%');
				break;

			case 'd':
			case 'i':
				type[2] = 'd';
				write_conversion(one, sizeof(one), &how, type);
				add(out, one, signed_value(&how, args));
				break;

			case 'u':
			case 'o':
			case 'x':
			case 'X':
				type[2] = how.type;
				write_conversion(one, sizeof(one), &how, type);
				add(out, one, unsigned_value(&how, args));
				break;

			case 'c':
				write_conversion(one, sizeof(one), &how, "c");
				add(out, one, va_arg(*args, int));
				break;

			case 's':
			{
				const char* text = va_arg(*args, const char*);

				write_conversion(one, sizeof(one), &how, "s");
				add(out, one, text != NULL ? text : "(null)");
				break;
			}

			case 'p':
				add_pointer(out, &how, at + 1, va_arg(*args, const void*));
				while (is_letter_or_digit(at[1]))
					at++;
				break;

			default:
				/* which value belongs to it is not known, nor is the rest */
				WARN_ONCE(1, "a format with an unknown part: %s\n", format);
				return;
		}
	}
}


#pragma GCC diagnostic pop


int
lx_vsnprintf(char* buffer, size_t size, const char* format, va_list args)
{
	struct output out = { buffer, size, 0 };
	va_list copy;

	/* an argument of this type cannot be passed on by its address */
	va_copy(copy, args);
	format_text(&out, format, &copy);
	va_end(copy);
	if (size != 0)
		buffer[min(out.length, size - 1)] = '\0';
	return out.length;
}


int
lx_snprintf(char* buffer, size_t size, const char* format, ...)
{
	va_list args;
	int length;

	va_start(args, format);
	length = lx_vsnprintf(buffer, size, format, args);
	va_end(args);
	return length;
}
