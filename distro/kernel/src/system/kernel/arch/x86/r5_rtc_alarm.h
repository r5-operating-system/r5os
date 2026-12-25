/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The alarm of the clock that wakes a sleeping computer (r5_suspend.cpp), for
 * S3 and for S0ix (r5_s2idle.cpp). Only the thread of the sleep uses it.
 */
#ifndef _KERNEL_ARCH_X86_R5_RTC_ALARM_H
#define _KERNEL_ARCH_X86_R5_RTC_ALARM_H


#include <ACPI.h>


bool r5_prepare_rtc_alarm(acpi_module_info* acpi, uint32 seconds);
void r5_set_rtc_alarm(acpi_module_info* acpi, uint32 seconds);
void r5_disarm_rtc_alarm(acpi_module_info* acpi);
bool r5_acknowledge_rtc_alarm();
	// In the clock's own interrupt: whether the alarm was the reason


#endif	/* _KERNEL_ARCH_X86_R5_RTC_ALARM_H */
