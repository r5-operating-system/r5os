/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Suspend to idle (S0ix), the rules that need no hardware, so that
 * scripts/test-sleep-order.sh can test them (docs/POWER.md, section 6): which
 * sleep state is used, what the firmware is told, and what ends the sleep.
 */
#ifndef _KERNEL_R5_SLEEP_IDLE_H
#define _KERNEL_R5_SLEEP_IDLE_H


#include <SupportDefs.h>

#include <stdio.h>
#include <string.h>

#include <r5_sleep_request.h>


//	#pragma mark - which state


enum r5_sleep_state {
	R5_SLEEP_STATE_NONE,
	R5_SLEEP_STATE_S3,
	R5_SLEEP_STATE_S0IX
};


/*!	The settings choose what is allowed, the firmware what is possible. Nobody
	gets S0ix without asking for it. \a testS0ix also takes a computer whose
	firmware does not offer it, for the test in QEMU.
*/
static inline r5_sleep_state
r5_choose_sleep_state(bool allowS3, bool allowS0ix, bool testS0ix,
	bool firmwareHasS0ix)
{
	if (testS0ix || (allowS0ix && firmwareHasS0ix))
		return R5_SLEEP_STATE_S0IX;
	if (allowS3)
		return R5_SLEEP_STATE_S3;
	return allowS0ix ? R5_SLEEP_STATE_S0IX : R5_SLEEP_STATE_NONE;
		// the check of S0ix then says what is missing
}


//	#pragma mark - what the firmware is told


// The _DSM of the LPS0 device (PNP0D80) has one set of functions for each
// UUID. Function 0 says which of the others there are, one bit for each.
enum {
	R5_LPS0_INTEL,
	R5_LPS0_MICROSOFT,

	R5_LPS0_INTERFACE_COUNT
};

struct r5_lps0_call {
	uint8		interface;
	uint8		function;
	const char*	name;
};

// The order of Linux 7.3.6 on a computer with an Intel processor whose
// firmware has both sets (recorded 14 Dec 2026). There the Intel functions do
// the work of 3 to 6, and those of Microsoft only 7 and 8, so both are called.
static const r5_lps0_call kR5LPS0Enter[] = {
	{ R5_LPS0_INTEL,		3, "display off" },
	{ R5_LPS0_MICROSOFT,	3, "display off" },
	{ R5_LPS0_MICROSOFT,	7, "standby entry" },
	{ R5_LPS0_MICROSOFT,	5, "low power entry" },
	{ R5_LPS0_INTEL,		5, "low power entry" }
};

static const r5_lps0_call kR5LPS0Leave[] = {
	{ R5_LPS0_INTEL,		6, "low power exit" },
	{ R5_LPS0_MICROSOFT,	6, "low power exit" },
	{ R5_LPS0_MICROSOFT,	8, "standby exit" },
	{ R5_LPS0_MICROSOFT,	4, "display on" },
	{ R5_LPS0_INTEL,		4, "display on" }
};


/*!	The functions that can be called: none without bit 0, which stands for
	function 0 itself.
*/
static inline uint32
r5_lps0_functions(const uint8* answer, size_t length)
{
	uint32 mask = 0;
	for (size_t i = 0; i < length && i < sizeof(mask); i++)
		mask |= (uint32)answer[i] << (i * 8);
	return (mask & 1) != 0 ? mask : 0;
}


/*!	Calls target.Call(call) for those of \a calls that the firmware has. */
template<typename Target, size_t kCount>
static inline int32
r5_lps0_run(Target& target, const uint32 (&masks)[R5_LPS0_INTERFACE_COUNT],
	const r5_lps0_call (&calls)[kCount])
{
	int32 count = 0;
	for (size_t i = 0; i < kCount; i++) {
		if ((masks[calls[i].interface] & (1u << calls[i].function)) == 0)
			continue;
		target.Call(calls[i]);
		count++;
	}
	return count;
}


//	#pragma mark - what ends the sleep


/*!	What may wake the computer in this sleep: the choices that are on, and what
	nobody can turn off.
*/
static inline uint32
r5_allowed_wake_sources(uint32 choices)
{
	return (choices & R5_WAKE_CHOICES) | R5_WAKE_POWER_BUTTON
		| R5_WAKE_SLEEP_BUTTON | R5_WAKE_CLOCK;
}


/*!	What kind of device an ID of the firmware (_HID or _CID) stands for, 0 when
	it is none that R5 lets wake the computer. The IDs PNP03xx are the
	keyboards and PNP0Fxx the mice of Microsoft's list of device IDs, both on
	PS/2; a laptop often has a _HID of its maker and one of these as _CID.
*/
static inline uint32
r5_wake_source_for_id(const char* id)
{
	if (id == NULL)
		return 0;
	if (strcmp(id, "PNP0C0C") == 0)
		return R5_WAKE_POWER_BUTTON;
	if (strcmp(id, "PNP0C0D") == 0)
		return R5_WAKE_LID;
	if (strcmp(id, "PNP0C0E") == 0)
		return R5_WAKE_SLEEP_BUTTON;
	if (strlen(id) != 7)
		return 0;
	if (strncmp(id, "PNP03", 5) == 0)
		return R5_WAKE_KEYBOARD;
	if (strncmp(id, "PNP0F", 5) == 0)
		return R5_WAKE_POINTER;
	return 0;
}


static inline const char*
r5_wake_name(uint32 reasons)
{
	// When there is more than one, the one that says most
	if ((reasons & R5_WAKE_LID) != 0)
		return "the lid";
	if ((reasons & R5_WAKE_POWER_BUTTON) != 0)
		return "the power button";
	if ((reasons & R5_WAKE_SLEEP_BUTTON) != 0)
		return "the sleep button";
	if ((reasons & R5_WAKE_KEYBOARD) != 0) {
		// a USB controller does not say which of the two it was
		return (reasons & R5_WAKE_POINTER) != 0
			? "the keyboard or mouse" : "the keyboard";
	}
	if ((reasons & R5_WAKE_POINTER) != 0)
		return "the mouse or touchpad";
	if ((reasons & R5_WAKE_CLOCK) != 0)
		return "the clock";
	return "nothing known";
}


/*!	The line in the syslog after every wake. \a others: how often something
	else came by. \a blocked: a driver keeps the processors out of their deep
	idle states.
*/
static inline void
r5_format_idle_sleep(char* text, size_t size, bigtime_t slept, uint32 reasons,
	uint32 others, bool blocked)
{
	snprintf(text, size, "S0ix: rested %lld ms, woken by %s, back to sleep "
		"after %u other events, processors %s", (long long)(slept / 1000),
		r5_wake_name(reasons), (unsigned)others, blocked
			? "kept out of their deepest state by a driver"
			: "free to use their deepest state");
}


#endif	/* _KERNEL_R5_SLEEP_IDLE_H */
