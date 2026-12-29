/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Apart from real_time_clock.cpp, so that scripts/test-sleep-order.sh can test
 * it on any computer.
 */
#ifndef _KERNEL_R5_RTC_H
#define _KERNEL_R5_RTC_H


#include <SupportDefs.h>


/*!	The time in UTC, in microseconds, when the hardware clock says
	\a hardwareTime (in seconds). \a timezoneOffset is positive east of
	Greenwich; a hardware clock that runs on local time is ahead by it.
	The opposite of what rtc_system_to_hw() does.
*/
static inline bigtime_t
r5_rtc_hardware_to_utc(uint64 hardwareTime, bool hardwareIsGMT,
	bigtime_t timezoneOffset)
{
	return (bigtime_t)hardwareTime * 1000000
		- (hardwareIsGMT ? 0 : timezoneOffset);
}


/*!	Whether \a hardware, the time the hardware clock says after a sleep, can be
	true. \a kept is what the system clock says; it stood still meanwhile. The
	hardware clock went on, so an earlier time means that it was reset or that
	its battery is empty. A clock that was a bit behind says one after a short
	sleep, too, and then the kept time is the better one as well.
*/
static inline bool
r5_rtc_is_after_sleep(bigtime_t hardware, bigtime_t kept)
{
	return hardware >= kept;
}


#endif	/* _KERNEL_R5_RTC_H */
