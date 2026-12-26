/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The power controller (PMC) of AMD's processors during S0ix: the messages, and
 * what its log says. It needs no hardware, so scripts/test-sleep-order.sh can
 * test it; the registers are in arch/x86/r5_s0ix_vendor.cpp. Where each value
 * comes from is in docs/design/SLEEP-S0IX-DIFF.md.
 */
#ifndef _KERNEL_R5_AMD_PMC_H
#define _KERNEL_R5_AMD_PMC_H


#include <SupportDefs.h>

#include <r5_sleep_idle.h>


// The registers of the mailbox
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


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
// from arch_s2idle.cpp of air/OS (airos-works/haiku), as of a4ddc481
struct r5_pmc_log {
	uint32	table_version;
	uint32	hint_count;
	uint32	s0i3_last_entry_status;
	uint32	time_in_s0i2;
	uint64	time_entering_s0i3_last;
	uint64	time_entering_s0i3_total;
	uint64	time_to_resume_last;
	uint64	time_to_resume_total;
	uint64	time_in_s0i3_last;
	uint64	time_in_s0i3_total;
	uint64	time_in_sw_drips_last;
	uint64	time_in_sw_drips_total;
	uint64	time_condition_not_met_last[32];
	uint64	time_condition_not_met_total[32];
} _PACKED;

static const char* const kR5PMCBlocks[] = {
	"DISPLAY", "CPU", "GFX", "VDD", "ACP", "VCN", "ISP", "NBIO", "DF",
	"USB3_0", "USB3_1", "LAPIC", "USB3_2", "USB3_3", "USB3_4", "USB4_0",
	"USB4_1", "MPM", "JPEG", "IPU", "UMSCH", "VPE"
};

static const char* const kR5PMCBlocks1AhModel70h[] = {
	"DISPLAY", "CPU", "GFX", "VDD", "VDD_CCX", "ACP", "VCN_0", "VCN_1",
	"ISP", "NBIO", "DF", "USB3_0", "USB3_1", "LAPIC", "USB3_2", "USB4_RT0",
	"USB4_RT1", "USB4_0", "USB4_1", "MPM", "JPEG_0", "JPEG_1", "IPU", "UMSCH",
	"VPE"
};
// SPDX-SnippetEnd


/*!	The only table of S0ix with device IDs: where this processor's power
	controller has its registers. A processor that is not here sleeps without
	it, by the generic path alone.
*/
struct r5_pmc_variant {
	uint16	root_complex;
		// device ID of the host bridge 0:0.0, vendor 0x1022
	uint16	message;
	uint16	idle_mask;
	uint8	block_count;
		// how many of kR5PMCBlocks it knows
	uint32	alarm_version;
		// From this version of its firmware on, it takes the alarm of the
		// clock with the message that the system is ready. 0: not known.
};

static const r5_pmc_variant kR5PMCVariants[] = {
	// our recording of 25 Dec 2026, firmware 64.72.0; FreeBSD's amdsmu
	{ 0x1630, 0x538, 0x094, 12, 0x404800 },
	// FreeBSD's amdsmu (sys/dev/amdsmu/amdsmu.h), not seen by us
	{ 0x14b5, 0x538, 0xd14, 12, 0 },
	// air/OS, and FreeBSD's amdsmu
	{ 0x14e8, 0x538, 0xd14, 21, 0 },
	// air/OS
	{ 0x1507, 0x938, 0xf14, 22, 0 },
	// air/OS, and FreeBSD's amdsmu
	{ 0x1122, 0x938, 0xf14, 22, 0 }
};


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


/*!	Reads the log after a sleep. \a slept: how long the hardware clock says it
	was, so that numbers that cannot be true are left out. \a active: the
	blocks this controller reports, one bit for each. The blocks are only of
	interest when they kept the computer out of S0i3 for most of the time: each
	one is on for a moment on the way in and out.
*/
static inline void
r5_pmc_read_log(const r5_pmc_log& log, uint32 active,
	const char* const* blocks, uint32 blockCount, bigtime_t slept,
	r5_sleep_depth& depth)
{
	const bigtime_t longest = slept + 2000000;
		// the hardware clock counts whole seconds
	const uint64 deepest = log.time_in_s0i3_last;
	if (deepest > (uint64)longest) {
		depth.deepest = -1;
		return;
	}
	depth.deepest = log.s0i3_last_entry_status != 0 ? deepest : 0;
	if (depth.deepest >= slept / 2)
		return;
	for (uint32 i = 0; i < blockCount && i < 32; i++) {
		const uint64 time = log.time_condition_not_met_last[i];
		if ((active & (1u << i)) == 0 || time == 0 || time > (uint64)longest)
			continue;
		const int32 percent = slept > 0
			? (int32)min_c(time * 100 / slept, 100) : 100;
		if (percent > 0)
			r5_add_blocker(depth, blocks[i], percent);
	}
}


#endif	/* _KERNEL_R5_AMD_PMC_H */
