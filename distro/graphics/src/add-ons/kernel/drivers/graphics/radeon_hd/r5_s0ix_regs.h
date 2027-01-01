/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the driver turns off around a sleep in S0ix on GC 9.3 (docs/GRAPHICS.md,
 * "The GPU around S0ix"): SDMA, the interrupt ring, the MMHUB and the
 * doorbells. The graphics engine (GC) is not here: no register of it is read
 * or written.
 *
 * The registers and their order are those of a register trace of a whole sleep
 * (25 Dec 2026). The values are not: before the sleep the driver keeps what is
 * in the registers, and after it the same values go back. Offsets are in bytes
 * in the register BAR. The MMHUB names are those of AMD's
 * mmhub_1_0_offset.h, NBIO nbio_7_0_offset.h, OTG and DMCUB
 * dcn_2_1_0_offset.h (all MIT).
 *
 * No kernel call in here, so that scripts/test-r5-s0ix-regs.cpp runs it.
 */
#ifndef R5_S0IX_REGS_H
#define R5_S0IX_REGS_H


#include <stddef.h>
#include <stdint.h>


struct r5_s0ix_io {
	uint32_t	(*read)(void* cookie, uint32_t offset);
	void		(*write)(void* cookie, uint32_t offset, uint32_t value);
	void*		cookie;
};


// NBIO
static const uint32_t kS0ixRemapHdpMem = 0x3934;
static const uint32_t kS0ixRemapHdpReg = 0x3938;
static const uint32_t kS0ixDoorbellAperture = 0x3780;
	// RCC_DOORBELL_APER_EN
static const uint32_t kS0ixSdmaDoorbellRange = 0x3bc0;
static const uint32_t kS0ixIhDoorbellRange = 0x3bc8;
static const uint32_t kS0ixInterruptCntl = 0x3844;
static const uint32_t kS0ixInterruptCntl2 = 0x3848;

// SDMA0
static const uint32_t kS0ixSdmaCntl = 0x49f0;
static const uint32_t kS0ixSdmaTrapEnable = 1u << 0;
static const uint32_t kS0ixSdmaRbCntl = 0x4b80;
static const uint32_t kS0ixSdmaIbCntl = 0x4ba8;
static const uint32_t kS0ixSdmaRingEnable = 1u << 0;

// The interrupt ring
static const uint32_t kS0ixIhRbCntl = 0x4480;
static const uint32_t kS0ixIhEnable = 1u << 0;
static const uint32_t kS0ixIhEnableIntr = 1u << 17;
static const uint32_t kS0ixIhOverflowClear = 1u << 31;
static const uint32_t kS0ixIhBase = 0x4484;
static const uint32_t kS0ixIhBaseHigh = 0x4488;
static const uint32_t kS0ixIhRptr = 0x448c;
static const uint32_t kS0ixIhWptr = 0x4490;
static const uint32_t kS0ixIhWptrAddressHigh = 0x4494;
static const uint32_t kS0ixIhWptrAddressLow = 0x4498;
static const uint32_t kS0ixIhDoorbell = 0x449c;
static const uint32_t kS0ixIhClient = 0x48b0;

// MMHUB
static const uint32_t kS0ixHubContexts = 16;
static const uint32_t kS0ixHubContextCntl = 0x69b00;
	// VM_CONTEXT0_CNTL, the others follow
static const uint32_t kS0ixHubStart = 0x69d2c;
static const uint32_t kS0ixHubEnd = 0x69dac;
	// VM_CONTEXT0_PAGE_TABLE_START/END_ADDR_LO32, 8 bytes for each context
static const uint32_t kS0ixHubL1 = 0x6a0cc;
	// MC_VM_MX_L1_TLB_CNTL
static const uint32_t kS0ixHubL1Enable = 1u << 0;
static const uint32_t kS0ixHubL1DriverModel = 1u << 6;
static const uint32_t kS0ixHubL2 = 0x69a00;
	// VM_L2_CNTL
static const uint32_t kS0ixHubL2Enable = 1u << 0;
static const uint32_t kS0ixHubL2Cntl2 = 0x69a04;
static const uint32_t kS0ixHubL2Invalidate = 3u;
	// both bits go back to 0 by themselves
static const uint32_t kS0ixHubL2Cntl3 = 0x69a08;

// The display engine, only to ask it something
static const uint32_t kS0ixOtgControl[] = { 0x14004, 0x14204, 0x14404, 0x14604 };
static const uint32_t kS0ixOtgOn = (1u << 0) | (1u << 16);
	// OTG_MASTER_EN and OTG_CURRENT_MASTER_EN_STATE
static const uint32_t kS0ixDmubCntl = 0x19d80;

static const uint32_t kS0ixGone = 0xffffffffu;
	// what a read gives when nothing answers


// In the order in which they go back. A run is "count" registers in a row.
struct r5_s0ix_run {
	uint32_t	offset;
	uint32_t	count;
};

static const r5_s0ix_run kS0ixBus[] = {
	{ kS0ixRemapHdpMem, 1 },
	{ kS0ixRemapHdpReg, 1 },
	{ kS0ixDoorbellAperture, 1 },
	{ kS0ixSdmaDoorbellRange, 1 },
	{ 0x3fcc, 1 },			// HDP
	{ 0x3d80, 1 },			// HDP: the memory of the CPU's window, low
	{ 0x3d88, 1 }			// and high
};

static const r5_s0ix_run kS0ixHub[] = {
	{ 0x69a1c, 1 },			// VM_L2_PROTECTION_FAULT_CNTL
	{ 0x69cac, 2 },			// VM_CONTEXT0_PAGE_TABLE_BASE_ADDR
	{ kS0ixHubStart, 2 },
	{ kS0ixHubEnd, 2 },
	{ 0x6a0c0, 1 },			// MC_VM_AGP_BASE
	{ 0x6a0bc, 1 },			// MC_VM_AGP_BOT
	{ 0x6a0b8, 1 },			// MC_VM_AGP_TOP
	{ 0x6a0c4, 2 },			// MC_VM_SYSTEM_APERTURE_LOW/HIGH_ADDR
	{ 0x6a060, 2 },			// MC_VM_SYSTEM_APERTURE_DEFAULT_ADDR
	{ 0x69a38, 2 },			// VM_L2_PROTECTION_FAULT_DEFAULT_ADDR
	{ 0x69a20, 1 },			// VM_L2_PROTECTION_FAULT_CNTL2
	{ kS0ixHubL1, 1 },
	{ kS0ixHubL2, 1 },
	{ kS0ixHubL2Cntl2, 1 },
	{ kS0ixHubL2Cntl3, 1 },
	{ 0x69a5c, 1 },			// VM_L2_CNTL4
	{ kS0ixHubContextCntl, 1 },
	{ 0x69a44, 6 }			// VM_L2_CONTEXT1_IDENTITY_APERTURE and
							// VM_L2_CONTEXT_IDENTITY_PHYSICAL_OFFSET
};
	// then the contexts 1 to 15: control, start and end

static const r5_s0ix_run kS0ixHubLast[] = {
	{ 0x69818, 6 },			// VM_L2_SAW_CONTEXT0_PAGE_TABLE_*
	{ 0x69810, 1 },			// VM_L2_SAW_CONTEXT0_CNTL
	{ 0x69830, 1 },			// VM_L2_SAW_CONTEXTS_DISABLE
	{ 0x6980c, 1 },			// VM_L2_SAW_CNTL4
	{ 0x69c1c, 36 }			// VM_INVALIDATE_ENG0..17_ADDR_RANGE
};

static const r5_s0ix_run kS0ixInterrupts[] = {
	{ kS0ixInterruptCntl2, 1 },
	{ kS0ixInterruptCntl, 1 },
	{ kS0ixIhClient, 1 },
	{ kS0ixIhBase, 1 },
	{ kS0ixIhBaseHigh, 1 },
	{ kS0ixIhRbCntl, 1 },
	{ kS0ixIhWptrAddressLow, 1 },
	{ kS0ixIhWptrAddressHigh, 1 },
	{ kS0ixIhDoorbell, 1 },
	{ kS0ixIhDoorbellRange, 1 }
};

static const r5_s0ix_run kS0ixSdma[] = {
	{ kS0ixSdmaRbCntl, 1 },
	{ kS0ixSdmaIbCntl, 1 },
	{ kS0ixSdmaCntl, 1 }
};


static const uint32_t kS0ixMaxSaved = 192;

struct r5_s0ix_saved {
	uint32_t	count;
	uint32_t	offset[kS0ixMaxSaved];
	uint32_t	value[kS0ixMaxSaved];
};


template<size_t kCount>
static inline void
r5_s0ix_keep(const r5_s0ix_io* io, r5_s0ix_saved* saved,
	const r5_s0ix_run (&runs)[kCount])
{
	for (size_t i = 0; i < kCount; i++) {
		for (uint32_t n = 0; n < runs[i].count; n++) {
			if (saved->count == kS0ixMaxSaved)
				return;
			uint32_t offset = runs[i].offset + n * 4;
			saved->offset[saved->count] = offset;
			saved->value[saved->count++] = io->read(io->cookie, offset);
		}
	}
}


static inline uint32_t
r5_s0ix_value(const r5_s0ix_saved* saved, uint32_t offset)
{
	for (uint32_t i = 0; i < saved->count; i++) {
		if (saved->offset[i] == offset)
			return saved->value[i];
	}
	return 0;
}


/*!	Writes the values of these registers back, in their order. */
template<size_t kCount>
static inline void
r5_s0ix_put(const r5_s0ix_io* io, const r5_s0ix_saved* saved,
	const r5_s0ix_run (&runs)[kCount])
{
	for (size_t i = 0; i < kCount; i++) {
		for (uint32_t n = 0; n < runs[i].count; n++) {
			uint32_t offset = runs[i].offset + n * 4;
			io->write(io->cookie, offset, r5_s0ix_value(saved, offset));
		}
	}
}


/*!	Whether the MMHUB answers. */
static inline bool
r5_s0ix_hub_answers(const r5_s0ix_io* io)
{
	return io->read(io->cookie, kS0ixHubL2) != kS0ixGone;
}


/*!	Waits after a wake until the MMHUB answers: \a pause is one millisecond.
	A second, as long as the reset waits for the chip. False: it does not, and
	nothing may be written to it.
*/
static const uint32_t kS0ixHubWait = 1000;

static inline bool
r5_s0ix_wait_hub(const r5_s0ix_io* io, void (*pause)(void*),
	uint32_t* _waited)
{
	*_waited = 0;
	while (!r5_s0ix_hub_answers(io)) {
		if (*_waited == kS0ixHubWait)
			return false;
		pause(io->cookie);
		(*_waited)++;
	}
	return true;
}


/*!	Whether the display engine answers, whatever it shows. */
static inline bool
r5_s0ix_display_answers(const r5_s0ix_io* io)
{
	if (io->read(io->cookie, kS0ixDmubCntl) != kS0ixGone)
		return true;
	for (size_t i = 0; i < sizeof(kS0ixOtgControl) / sizeof(uint32_t); i++) {
		if (io->read(io->cookie, kS0ixOtgControl[i]) != kS0ixGone)
			return true;
	}
	return false;
}


/*!	The number of screens that the display engine still draws. */
static inline uint32_t
r5_s0ix_screens_on(const r5_s0ix_io* io)
{
	uint32_t on = 0;
	for (size_t i = 0; i < sizeof(kS0ixOtgControl) / sizeof(uint32_t); i++) {
		uint32_t control = io->read(io->cookie, kS0ixOtgControl[i]);
		if (control != kS0ixGone && (control & kS0ixOtgOn) != 0)
			on++;
	}
	return on;
}


static inline void
r5_s0ix_save(const r5_s0ix_io* io, r5_s0ix_saved* saved)
{
	saved->count = 0;
	r5_s0ix_keep(io, saved, kS0ixBus);
	r5_s0ix_keep(io, saved, kS0ixHub);
	for (uint32_t i = 1; i < kS0ixHubContexts; i++) {
		const r5_s0ix_run context[] = {
			{ kS0ixHubContextCntl + i * 4, 1 },
			{ kS0ixHubStart + i * 8, 2 },
			{ kS0ixHubEnd + i * 8, 2 }
		};
		r5_s0ix_keep(io, saved, context);
	}
	r5_s0ix_keep(io, saved, kS0ixHubLast);
	r5_s0ix_keep(io, saved, kS0ixInterrupts);
	r5_s0ix_keep(io, saved, kS0ixSdma);
}


static inline void
r5_s0ix_clear(const r5_s0ix_io* io, const r5_s0ix_saved* saved, uint32_t offset,
	uint32_t bits)
{
	io->write(io->cookie, offset, r5_s0ix_value(saved, offset) & ~bits);
}


/*!	SDMA, the interrupt ring, the MMHUB and the doorbells off, after
	r5_s0ix_save(). Nothing may use them any more.
*/
static inline void
r5_s0ix_off(const r5_s0ix_io* io, const r5_s0ix_saved* saved)
{
	r5_s0ix_clear(io, saved, kS0ixSdmaCntl, kS0ixSdmaTrapEnable);
	r5_s0ix_clear(io, saved, kS0ixSdmaRbCntl, kS0ixSdmaRingEnable);
	r5_s0ix_clear(io, saved, kS0ixSdmaIbCntl, kS0ixSdmaRingEnable);

	r5_s0ix_clear(io, saved, kS0ixIhRbCntl, kS0ixIhEnable | kS0ixIhEnableIntr);
	io->write(io->cookie, kS0ixIhRptr, 0);
	io->write(io->cookie, kS0ixIhWptr, 0);

	for (uint32_t i = 0; i < kS0ixHubContexts; i++)
		io->write(io->cookie, kS0ixHubContextCntl + i * 4, 0);
	r5_s0ix_clear(io, saved, kS0ixHubL1,
		kS0ixHubL1Enable | kS0ixHubL1DriverModel);
	r5_s0ix_clear(io, saved, kS0ixHubL2, kS0ixHubL2Enable);
	io->write(io->cookie, kS0ixHubL2Cntl3, 0);

	io->write(io->cookie, kS0ixDoorbellAperture, 0);
}


/*!	Everything as it was. The interrupt ring starts at 0: the caller has
	emptied its memory.
*/
static inline void
r5_s0ix_on(const r5_s0ix_io* io, const r5_s0ix_saved* saved)
{
	r5_s0ix_put(io, saved, kS0ixBus);

	r5_s0ix_put(io, saved, kS0ixHub);
	for (uint32_t i = 1; i < kS0ixHubContexts; i++) {
		const r5_s0ix_run context[] = {
			{ kS0ixHubContextCntl + i * 4, 1 },
			{ kS0ixHubStart + i * 8, 2 },
			{ kS0ixHubEnd + i * 8, 2 }
		};
		r5_s0ix_put(io, saved, context);
	}
	r5_s0ix_put(io, saved, kS0ixHubLast);
	io->write(io->cookie, kS0ixHubL2Cntl2,
		r5_s0ix_value(saved, kS0ixHubL2Cntl2) | kS0ixHubL2Invalidate);

	const uint32_t ring = r5_s0ix_value(saved, kS0ixIhRbCntl)
		& ~kS0ixIhOverflowClear;
	const uint32_t ringOff = ring & ~(kS0ixIhEnable | kS0ixIhEnableIntr);
	io->write(io->cookie, kS0ixIhRbCntl, ringOff);
	io->write(io->cookie, kS0ixIhRptr, 0);
	io->write(io->cookie, kS0ixIhWptr, 0);
	for (size_t i = 0; i < sizeof(kS0ixInterrupts) / sizeof(r5_s0ix_run); i++) {
		const uint32_t offset = kS0ixInterrupts[i].offset;
		io->write(io->cookie, offset, offset == kS0ixIhRbCntl
			? ringOff | kS0ixIhOverflowClear : r5_s0ix_value(saved, offset));
	}
	io->write(io->cookie, kS0ixIhWptr, 0);
	io->write(io->cookie, kS0ixIhRptr, 0);
	io->write(io->cookie, kS0ixIhRbCntl, ring);

	r5_s0ix_put(io, saved, kS0ixSdma);
}


/*!	How many registers do not have the value from before, for the log. \a _first
	is the first of them. Left out are the bits that the hardware clears by
	itself.
*/
static inline uint32_t
r5_s0ix_differs(const r5_s0ix_io* io, const r5_s0ix_saved* saved,
	uint32_t* _first)
{
	uint32_t count = 0;
	for (uint32_t i = 0; i < saved->count; i++) {
		uint32_t ignore = 0;
		if (saved->offset[i] == kS0ixHubL2Cntl2)
			ignore = kS0ixHubL2Invalidate;
		else if (saved->offset[i] == kS0ixIhRbCntl)
			ignore = kS0ixIhOverflowClear;
		uint32_t now = io->read(io->cookie, saved->offset[i]);
		if (((now ^ saved->value[i]) & ~ignore) != 0 && count++ == 0)
			*_first = saved->offset[i];
	}
	return count;
}


#endif	// R5_S0IX_REGS_H
