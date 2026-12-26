/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The power controller (PMC) of AMD's processors during S0ix: where it is, the
 * messages, and its log. It needs no hardware, so scripts/test-sleep-order.sh can
 * test it; the registers are in arch/x86/r5_s0ix_vendor.cpp. Where each value
 * comes from is in docs/design/SLEEP-S0IX-DIFF.md.
 */
#ifndef _KERNEL_R5_AMD_PMC_H
#define _KERNEL_R5_AMD_PMC_H


#include <OS.h>
#include <SupportDefs.h>

#include <stdio.h>
#include <string.h>


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2025 The FreeBSD Foundation
// SPDX-License-Identifier: BSD-2-Clause
// The registers, messages and host bridges are data of FreeBSD's amdsmu
// (sys/dev/amdsmu, developed by Aymeric Wibo). Those of 0x1630 are the same in
// our recording of 25 Dec 2026.
static const uint32 kR5PMCBaseLow = 0x13b102e8;
static const uint32 kR5PMCBaseHigh = 0x13b102ec;
	// where the address of the mailbox is, on the management network
static const uint32 kR5PMCResponse = 0x980;
static const uint32 kR5PMCArgument = 0x9bc;

enum {
	R5_PMC_VERSION			= 0x02,
	R5_PMC_READY_TO_SLEEP	= 0x03,
	R5_PMC_LOG_ADDRESS_HIGH	= 0x04,
	R5_PMC_LOG_ADDRESS_LOW	= 0x05,
	R5_PMC_LOG_START		= 0x06,
	R5_PMC_LOG_RESET		= 0x07,
	R5_PMC_LOG_WRITE		= 0x08,
	R5_PMC_BLOCKS			= 0x09
};

static const uint32 kR5PMCResponseOK = 0x01;

/*!	The only table of S0ix with device IDs: where this processor's power
	controller has its registers. A processor that is not here sleeps without
	it, by the generic path alone.
*/
struct r5_pmc_variant {
	uint16	root_complex;
		// device ID of the host bridge 0:0.0, vendor 0x1022
	uint16	message;
	uint16	idle_mask;
	uint32	alarm_version;
		// From this version of its firmware on, it takes the alarm of the
		// clock with the message that the system is ready. 0: not known.
		// (from our recording: firmware 64.72.0)
};

static const r5_pmc_variant kR5PMCVariants[] = {
	{ 0x1630, 0x538, 0x094, 0x404800 },
	{ 0x14b5, 0x538, 0xd14, 0 },
	{ 0x14e8, 0x538, 0xd14, 0 },
	{ 0x1122, 0x938, 0xf14, 0 }
};
// SPDX-SnippetEnd

// How long the controller gets for an answer, and how often it is asked
static const bigtime_t kR5PMCLimit = 1000000;
static const bigtime_t kR5PMCInterval = 50;

static const size_t kR5PMCLogSize = 0x250;
	// what Linux mapped of the log in our recording


static inline const r5_pmc_variant*
r5_find_pmc(uint16 vendor, uint16 device)
{
	for (size_t i = 0; vendor == 0x1022 && i < B_COUNT_OF(kR5PMCVariants);
			i++) {
		if (kR5PMCVariants[i].root_complex == device)
			return kR5PMCVariants + i;
	}
	return NULL;
}


static inline phys_addr_t
r5_pmc_base(uint32 low, uint32 high)
{
	return ((phys_addr_t)(high & 0xffff) << 32) + (low & 0xfff00000) + 0x10000;
}


/*!	Whether the kernel may use \a size bytes at an address that the hardware
	named: a wrong answer must not end in memory that somebody else uses.
	\a isRAM(phys_addr_t) says whether the kernel has that page as its memory.
*/
template<typename IsRAM>
static inline bool
r5_pmc_address_ok(uint64 address, size_t size, IsRAM isRAM)
{
	const uint64 kEnd = 1ULL << 52;
		// more physical addresses are not possible on x86-64
	if (address == 0 || (address & 7) != 0 || address >= kEnd
		|| size > kEnd - address) {
		return false;
	}
	for (uint64 page = address & ~(uint64)(B_PAGE_SIZE - 1);
			page < address + size; page += B_PAGE_SIZE) {
		if (isRAM((phys_addr_t)page))
			return false;
	}
	return true;
}


/*!	What goes with R5_PMC_READY_TO_SLEEP: bit 0 is yes, the upper half the
	seconds until the clock wakes the computer, 0 for never.
*/
static inline uint32
r5_pmc_sleep_argument(const r5_pmc_variant& variant, uint32 version,
	uint32 wakeAfter)
{
	const bool takesAlarm = variant.alarm_version != 0
		&& version >= variant.alarm_version;
	if (!takesAlarm || wakeAfter > 0xffff)
		return 1;
	return (wakeAfter << 16) | 1;
}


/*!	Registers has uint32 Read(uint32 offset), void Write(uint32 offset,
	uint32 value) and bool Wait(bigtime_t* _waited), which waits a bit, adds
	that to \a _waited, and says no once it is too long.
*/
template<typename Registers>
static inline status_t
r5_pmc_wait(Registers& registers, uint32* _response)
{
	bigtime_t waited = 0;
	while ((*_response = registers.Read(kR5PMCResponse)) == 0) {
		if (!registers.Wait(&waited))
			return B_TIMED_OUT;
	}
	return B_OK;
}


/*!	Sends one message. \a _answer: what the controller put in the place of the
	argument, NULL when it has nothing to say.
*/
template<typename Registers>
static inline status_t
r5_pmc_send(Registers& registers, const r5_pmc_variant& variant, uint32 message,
	uint32 argument, uint32* _answer = NULL)
{
	uint32 response;
	if (r5_pmc_wait(registers, &response) != B_OK)
		return B_BUSY;
			// it still works on the one before
	registers.Write(kR5PMCResponse, 0);
	registers.Write(kR5PMCArgument, argument);
	registers.Write(variant.message, message);
	status_t status = r5_pmc_wait(registers, &response);
	if (status != B_OK)
		return status;
	if (response != kR5PMCResponseOK)
		return B_NOT_ALLOWED;
	if (_answer != NULL)
		*_answer = registers.Read(kR5PMCArgument);
	return B_OK;
}


/*!	The controller as a sleep uses it. One that does not answer is left alone
	until the next start, because each message then costs a second. But when it
	was told that the system is ready and only did not answer in time, it may
	have heard it all the same. So that is taken back first, once.
*/
template<typename Registers>
struct r5_pmc_controller {
	Registers				registers;
	const r5_pmc_variant*	variant;
		// NULL without a controller, and when it is left alone
	bool					silent;
	bool					ready;
		// It was, or can have been, told that the system is ready.

	status_t Send(uint32 message, uint32 argument, uint32* _answer = NULL)
	{
		if (variant == NULL || silent)
			return B_NO_INIT;
		status_t status = r5_pmc_send(registers, *variant, message, argument,
			_answer);
		silent = status == B_BUSY || status == B_TIMED_OUT;
		return status;
	}

	status_t Ready(uint32 argument)
	{
		status_t status = Send(R5_PMC_READY_TO_SLEEP, argument);
		ready = status == B_OK || status == B_TIMED_OUT;
			// With the other answers it was not sent, or was refused.
		return status;
	}

	/*!	After every sleep. */
	status_t TakeBack()
	{
		status_t status = B_OK;
		if (variant != NULL && ready) {
			status = r5_pmc_send(registers, *variant, R5_PMC_READY_TO_SLEEP,
				0);
			silent |= status == B_BUSY || status == B_TIMED_OUT;
		}
		ready = false;
		if (silent)
			variant = NULL;
		return status;
	}
};


/*!	The log after a sleep, as text: the 32-bit words that are not 0, each with
	its place in bytes. What the places mean is not known from a source that R5
	can use; a sleep of a known length shows which one holds that time.
	Returns the place to go on with, \a size at the end.
*/
static inline size_t
r5_pmc_format_log(const uint32* log, size_t size, size_t from, char* text,
	size_t textSize)
{
	size_t length = 0;
	text[0] = '\0';
	for (; from < size; from += 4) {
		if (log[from / 4] == 0)
			continue;
		char word[32];
		snprintf(word, sizeof(word), " %u:%u", (unsigned)from,
			(unsigned)log[from / 4]);
		if (length + strlen(word) >= textSize)
			break;
		strcpy(text + length, word);
		length += strlen(word);
	}
	return from;
}


#endif	/* _KERNEL_R5_AMD_PMC_H */
