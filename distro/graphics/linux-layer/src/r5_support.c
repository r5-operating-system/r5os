/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Messages of the layer, on lx/haiku.h.
 */


#include <lx/haiku.h>
#include <r5_layer_haiku.h>


static bool sSilent;
static void (*sHook)(const char* line);
static atomic_t sInHook = ATOMIC_INIT(0);


void
lx_layer_log(int on)
{
	WRITE_ONCE(sSilent, !on);
}


void
lx_layer_log_also(void (*hook)(const char* line))
{
	smp_store_mb(sHook, hook);
	while (hook == NULL && atomic_read_acquire(&sInHook) != 0)
		lx_haiku_yield();
}


static void
tell_hook(const char* line)
{
	void (*hook)(const char* line);

	atomic_inc(&sInHook);
	smp_mb__after_atomic();
	hook = READ_ONCE(sHook);
	if (hook != NULL)
		hook(line);
	atomic_dec_return_release(&sInHook);
}


void
lx_layer_step(const char* format, ...)
{
	char line[160];
	va_list args;

	if (READ_ONCE(sHook) == NULL)
		return;
	va_start(args, format);
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	tell_hook(line);
}


int
_printk(const char* format, ...)
{
	char line[512];
	va_list args;
	int length;

	if (READ_ONCE(sSilent))
		return 0;
	/* Linux puts the level in front: a 1 and one character */
	if (format[0] == '\1' && format[1] != '\0')
		format += 2;
	va_start(args, format);
	length = vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	/* a line of its own, also when its end did not fit or the driver forgot it */
	if (length > (int)sizeof(line) - 2)
		length = sizeof(line) - 2;
	if (length > 0 && line[length - 1] != '\n') {
		line[length++] = '\n';
		line[length] = '\0';
	}
	lx_haiku_log(line);
	if (READ_ONCE(sHook) != NULL)
		tell_hook(line);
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
	if (READ_ONCE(sSilent))
		return;
	_printk("warning at %s:%d %s(): %s\n", file, line, function, condition);
	lx_haiku_dump_stack();
}


void
refcount_warn_saturate(refcount_t* count, enum refcount_saturation_type type)
{
	/* stays far from zero, so the object leaks instead of being freed twice */
	refcount_set(count, REFCOUNT_SATURATED);
	if (READ_ONCE(sSilent))
		return;
	_printk("reference count wrong (%d)\n", (int)type);
	lx_haiku_dump_stack();
}


ssize_t
lx_strscpy(char* to, const char* from, size_t size)
{
	size_t length;

	if (size == 0)
		return -E2BIG;
	for (length = 0; length < size - 1 && from[length] != '\0'; length++)
		to[length] = from[length];
	to[length] = '\0';
	return from[length] == '\0' ? (ssize_t)length : -E2BIG;
}


int
vscnprintf(char* buffer, size_t size, const char* format, va_list args)
{
	int length = vsnprintf(buffer, size, format, args);

	if (size == 0)
		return 0;
	return length < (int)size ? length : (int)size - 1;
}


int
scnprintf(char* buffer, size_t size, const char* format, ...)
{
	va_list args;
	int length;

	va_start(args, format);
	length = vscnprintf(buffer, size, format, args);
	va_end(args);
	return length;
}


char*
kvasprintf(gfp_t gfp, const char* format, va_list args)
{
	va_list again;
	int length;
	char* text;

	va_copy(again, args);
	length = vsnprintf(NULL, 0, format, again);
	va_end(again);
	text = kmalloc(length + 1, gfp);
	if (text != NULL)
		vsnprintf(text, length + 1, format, args);
	return text;
}


char*
kasprintf(gfp_t gfp, const char* format, ...)
{
	va_list args;
	char* text;

	va_start(args, format);
	text = kvasprintf(gfp, format, args);
	va_end(args);
	return text;
}


/* one page, as the files of Linux's sysfs have */
int
sysfs_emit(char* page, const char* format, ...)
{
	va_list args;
	int length;

	va_start(args, format);
	length = vscnprintf(page, PAGE_SIZE, format, args);
	va_end(args);
	return length;
}


int
sysfs_emit_at(char* page, int at, const char* format, ...)
{
	va_list args;
	int length;

	if (WARN_ON(at < 0 || at >= (int)PAGE_SIZE))
		return 0;
	va_start(args, format);
	length = vscnprintf(page + at, PAGE_SIZE - at, format, args);
	va_end(args);
	return length;
}


/* #pragma mark - the calendar */


void
time64_to_tm(time64_t seconds, int offset, struct tm* calendar)
{
	static const int kDaysBefore[] = { 0, 31, 59, 90, 120, 151, 181, 212, 243,
		273, 304, 334, 365 };
	s64 days, year, left;
	bool leap;
	int month;

	seconds += offset;
	days = seconds / 86400;
	left = seconds % 86400;
	if (left < 0) {
		left += 86400;
		days--;
	}
	calendar->tm_hour = left / 3600;
	calendar->tm_min = left / 60 % 60;
	calendar->tm_sec = left % 60;
	/* 1 January 1970 was a Thursday */
	calendar->tm_wday = ((days + 4) % 7 + 7) % 7;

	/* never too low, and one too high for about every 1,500 years */
	#define DAYS_BEFORE_YEAR(year) \
		(((year) - 1) * 365 + ((year) - 1) / 4 - ((year) - 1) / 100 \
			+ ((year) - 1) / 400)
	days += DAYS_BEFORE_YEAR(1970);
	year = days / 365 + 1;
	while (DAYS_BEFORE_YEAR(year) > days)
		year--;
	days -= DAYS_BEFORE_YEAR(year);
	#undef DAYS_BEFORE_YEAR

	leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
	calendar->tm_yday = days;
	calendar->tm_year = year - 1900;
	/* 29 February is its own case, and after it the year is an ordinary one */
	if (leap && days == 59) {
		calendar->tm_mon = 1;
		calendar->tm_mday = 29;
		return;
	}
	if (leap && days > 59)
		days--;
	for (month = 0; days >= kDaysBefore[month + 1]; month++)
		;
	calendar->tm_mon = month;
	calendar->tm_mday = days - kDaysBefore[month] + 1;
}
