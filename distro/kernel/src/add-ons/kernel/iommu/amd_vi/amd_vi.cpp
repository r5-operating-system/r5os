/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	AMD-Vi (the AMD IOMMU) in pass-through, for the DMA mapping layer
	(r5_iommu.h, generic/dma/v1).

	Round 1 of issue #4719. The order of every register write, the bits and
	the commands follow the Linux reference capture and the whole-path
	comparison in docs/design/IOMMU-RESEARCH.md, section 8 (field layouts
	from the AMD I/O Virtualization Technology specification, document
	48882; nothing is copied from Linux). In short:

	- One unit per IOMMU device id, from the highest IVHD type this module
	  reads (40h, else 11h, else 10h).
	- One device table for PCI segment 0. Every device id an IVHD entry
	  names is pass-through (V 1, TV 1, mode 0, IR 1, IW 1, domain 1); every
	  other id is blocked for DMA, as in Linux. IV stays 0: interrupts pass
	  unchanged. Interrupt remapping is a later round.
	- Start: everything off, flags, device table, command buffer, event
	  log, GTEn, IommuEn, then INVALIDATE_IOMMU_ALL and COMPLETION_WAIT.
	- The event log is read once a second by a kernel daemon and once more
	  at shutdown, where a shutdown hook turns every unit off again.

	Deliberate differences from Linux (section 8.8): no interrupt
	remapping, x2APIC remapping, IntCapXT or guest vAPIC; the event log is
	polled; no PPR log; every id in an IVHD range is pass-through, not only
	the devices that exist; no performance counters, no PCI config access.

	Round 2 (section 9): translate_device() moves one requester to a domain
	of its own: an AMD-Vi v1 I/O page table of three levels (39-bit device
	addresses), DTE mode 3, the IVMD ranges for that requester mapped one
	to one. Device addresses come from a bitmap over [1 MiB, 2 GiB), each
	run aligned to its size rounded up to a power of two pages. Strict
	invalidation: every map and unmap sends INVALIDATE_IOMMU_PAGES for the
	range and waits for COMPLETION_WAIT before it returns, and an unmapped
	range is free for reuse only after that.
*/


#include <r5_iommu.h>

#include <DMA.h>

#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ACPI.h>
#include <KernelExport.h>
#include <PCI.h>

#include <lock.h>
#include <r5_shutdown.h>
#include <r5_sleep.h>
#include <util/AutoLock.h>
#include <vm/vm.h>

extern "C" {
#	include "acpi.h"
}


#define TRACE_ALWAYS(a...)	dprintf("amd_vi: " a)


// MMIO registers (AMD IOMMU specification, "MMIO Registers")
static const uint32 kRegDeviceTableBase		= 0x0000;
static const uint32 kRegCommandBufferBase	= 0x0008;
static const uint32 kRegEventLogBase		= 0x0010;
static const uint32 kRegControl				= 0x0018;
static const uint32 kRegExclusionBase		= 0x0020;
static const uint32 kRegExclusionLimit		= 0x0028;
static const uint32 kRegExtendedFeature		= 0x0030;
static const uint32 kRegCommandHead			= 0x2000;
static const uint32 kRegCommandTail			= 0x2008;
static const uint32 kRegEventHead			= 0x2010;
static const uint32 kRegEventTail			= 0x2018;
static const uint32 kRegStatus				= 0x2020;
	// Everything this module touches is below 0x4000; the performance
	// counters above it are not used.
static const size_t kMMIOSize				= 0x4000;
static const uint32 kRingOffsetMask			= 0x7fff0;	// head/tail 18:4

// Control register bits
enum {
	kControlIommuEn		= 0,
	kControlHtTunEn		= 1,
	kControlEventLogEn	= 2,
	kControlEventIntEn	= 3,
	kControlPassPW		= 8,
	kControlResPassPW	= 9,
	kControlCoherent	= 10,
	kControlIsoc		= 11,
	kControlCmdBufEn	= 12,
	kControlPPRLogEn	= 13,
	kControlPprIntEn	= 14,
	kControlPPREn		= 15,
	kControlGTEn		= 16,
	kControlGAEn		= 17,
	kControlSmiFEn		= 22,
	kControlSmiFLogEn	= 24,
	kControlGALogEn		= 28,
	kControlGAIntEn		= 29,
	kControlXTEn		= 50,
	kControlIntCapXTEn	= 51,
	kControlIRTCacheDis	= 59,
};
static const uint32 kControlGAMEnShift		= 25;
static const uint64 kControlGAMEnMask		= 7ULL << kControlGAMEnShift;
static const uint32 kControlInvTimeOutShift	= 5;
static const uint64 kControlInvTimeOutMask	= 7ULL << kControlInvTimeOutShift;
static const uint64 kInvTimeOut1s			= 4;

// Status register bits
static const uint32 kStatusEventOverflow	= 1u << 0;

// Extended feature register bits
static const uint64 kFeatureGTSup	= 1ULL << 4;
static const uint64 kFeatureIASup	= 1ULL << 6;

// IVHD flags: ACPICA's ACPI_IVHD_TT_ENABLE, _PASS_PW, _RES_PASS_PW and
// _ISOC (actbl2.h); ACPICA has no name for Coherent (bit 5).
static const uint8 kIVHDCoherent	= 0x20;

// IVinfo (ACPI_TABLE_IVRS::Info); ACPICA names only the size fields.
static const uint32 kIVinfoEFRSup		= 1u << 0;
static const uint32 kIVinfoDMARemap		= 1u << 1;

// Rings: 512 entries of 16 bytes each, length field 9 (2^9), like Linux.
static const uint32 kRingEntries		= 512;
static const uint32 kRingSize			= kRingEntries * 16;
static const uint64 kRingLengthField	= 9ULL << 56;

// Device table: 65536 entries of 32 bytes, size field 0x1ff (2 MiB).
static const uint32 kDeviceIDs			= 65536;
static const size_t kDeviceTableSize	= kDeviceIDs * 32;

// Device table entry bits (quadword, bit)
static const uint64 kDTEValid			= 1ULL << 0;
static const uint64 kDTETranslation		= 1ULL << 1;
static const uint64 kDTEReadAllowed		= 1ULL << 61;
static const uint64 kDTEWriteAllowed	= 1ULL << 62;
	// quadword 1: domain id 15:0, SysMgt 41:40 (bits 105:104)
	// quadword 2: INITPass 56, EIntPass 57, NMIPass 58, Lint0Pass 62,
	//             Lint1Pass 63 (bits 184..191), see apply_setting()

// Pass-through entries all use this domain id, the first one Linux hands
// out; 0 stays unused.
static const uint16 kPassThroughDomain	= 1;

// Commands (opcode in bits 63:60 of the first quadword)
static const uint32 kCommandCompletionWait		= 0x01;
static const uint32 kCommandInvalidateDTE		= 0x02;
static const uint32 kCommandInvalidatePages		= 0x03;
static const uint32 kCommandInvalidateAll		= 0x08;

static const bigtime_t kWaitLimit = 1000000;	// 1 s
static const uint32 kMaxUnits = 8;
static const uint32 kMaxEventsPerPoll = 32;

// Round 2: translation (AMD IOMMU specification, "I/O Page Tables for Host
// Translations"; layout cross-checked against Linux io_pgtable.c, read
// only).
static const uint32 kDTEModeShift			= 9;	// DTE bits 11:9
static const uint64 kAddressMask			= 0x000ffffffffff000ULL;	// 51:12
static const uint64 kPTEPresent				= 1ULL << 0;
static const uint32 kPTENextLevelShift		= 9;	// 11:9, 0 = leaf
static const uint64 kPTEForceCoherent		= 1ULL << 60;
static const uint64 kPTEReadAllowed			= 1ULL << 61;
static const uint64 kPTEWriteAllowed		= 1ULL << 62;
static const uint32 kPageTableLevels		= 3;	// 3 x 9 + 12 = 39 bits
static const uint64 kDeviceAddressLimit		= 1ULL << 39;
static const uint32 kTableEntries			= 512;

// Device addresses: [1 MiB, 2 GiB), below 4 GiB for 32-bit devices and far
// from the MSI window at 0xfee00000. Page 0 is never handed out.
static const uint64 kIOVAStart				= 1ULL << 20;
static const uint64 kIOVAEnd				= 1ULL << 31;
static const uint32 kIOVAPages				= kIOVAEnd / B_PAGE_SIZE;

static const uint32 kMaxDomains				= 32;
static const uint16 kFirstTranslatedDomain	= kPassThroughDomain + 1;
static const uint32 kTableChunkPages		= 16;
	// 1 root + 2 + 1024 tables cover the whole window; IVMD ranges add a
	// few
static const uint32 kMaxTableChunks			= 72;
static const uint32 kMaxIVMD				= 16;
static const uint32 kNoPage					= ~(uint32)0;

// IO_PAGE_FAULT flags (event bits 27:16)
static const uint32 kFaultInterrupt			= 1u << 3;
static const uint32 kFaultPresent			= 1u << 4;
static const uint32 kFaultWrite				= 1u << 5;
static const uint32 kFaultPermission		= 1u << 6;
static const uint32 kFaultReservedBit		= 1u << 7;
static const uint32 kFaultTranslationReq	= 1u << 8;


struct amd_vi_ivmd {
	uint8		type;		// 20h all, 21h one id, 22h a range of ids
	uint8		flags;		// ACPI_IVMD_*
	uint16		first;
	uint16		last;
	uint64		start;
	uint64		length;
};


struct amd_vi_table_chunk {
	area_id		area;
	uint8*		address;
	phys_addr_t	physical;
	uint32		used;		// tables handed out
};


struct amd_vi_domain {
	uint16				id;
	uint16				requester;
	uint64*				root;
	phys_addr_t			rootPhysical;
	amd_vi_table_chunk	chunks[kMaxTableChunks];
	uint32				chunkCount;
	uint64*				used;		// one bit per device page, 1 = taken
	uint32				hint;		// where the next search starts
	uint32				mappings;
};


struct amd_vi_unit {
	uint16				segment;
	uint16				deviceID;
	uint8				ivhdType;
	uint8				ivhdFlags;
	uint64				base;
	uint64				efr;
	const uint8*		entries;		// the IVHD device entries
	uint32				entriesLength;

	area_id				mmioArea;
	volatile uint8*		mmio;

	uint64				firmwareControl;
	uint64				firmwareDeviceTable;
	uint64				firmwareCommandBuffer;
	uint64				firmwareEventLog;

	area_id				ringArea;
	uint8*				commands;
	phys_addr_t			commandsPhysical;
	uint32				commandTail;
	uint8*				events;
	phys_addr_t			eventsPhysical;
	volatile uint64*	semaphore;
	phys_addr_t			semaphorePhysical;
	uint64				semaphoreValue;

	bool				on;
	uint64				eventCount;
};


static amd_vi_unit sUnits[kMaxUnits];
static uint32 sUnitCount;
static area_id sDeviceTableArea = -1;
static uint64* sDeviceTable;
static phys_addr_t sDeviceTablePhysical;
static uint8 sPassThrough[kDeviceIDs / 8];
// Round 2: ids whose requests carry another id (alias select or alias
// range), and ids that other ids' requests show up as. Neither is
// translated: their entry is shared.
static uint8 sHasAlias[kDeviceIDs / 8];
static uint8 sIsAliasTarget[kDeviceIDs / 8];
static amd_vi_ivmd sIVMD[kMaxIVMD];
static uint32 sIVMDCount;
static amd_vi_domain* sDomains[kMaxDomains];
static uint32 sDomainCount;
static uint16 sNextDomainID = kFirstTranslatedDomain;
static pci_module_info* sPCI;
	// only to stop a translated device's DMA at shutdown (section 9)
static bool sStarted;
static bool sDaemonRegistered;
static bool sHookRegistered;
static mutex sLock = MUTEX_INITIALIZER("amd_vi");


//	#pragma mark - registers


static inline uint64
read64(const amd_vi_unit* unit, uint32 offset)
{
	return *(volatile uint64*)(unit->mmio + offset);
}


static inline void
write64(amd_vi_unit* unit, uint32 offset, uint64 value)
{
	*(volatile uint64*)(unit->mmio + offset) = value;
}


static inline uint32
read32(const amd_vi_unit* unit, uint32 offset)
{
	return *(volatile uint32*)(unit->mmio + offset);
}


static inline void
write32(amd_vi_unit* unit, uint32 offset, uint32 value)
{
	*(volatile uint32*)(unit->mmio + offset) = value;
}


//! One read-modify-write of the control register per bit, as Linux does.
static void
set_control_bit(amd_vi_unit* unit, uint32 bit, bool on)
{
	uint64 control = read64(unit, kRegControl);
	if (on)
		control |= 1ULL << bit;
	else
		control &= ~(1ULL << bit);
	write64(unit, kRegControl, control);
}


/*!	Section 8.2 step 2a: features R5 does not set up, off.
	Linux (drivers/iommu/amd/init.c) clears only the nine bits of
	iommu_disable() and then sets the ones it uses itself in
	early_enable_iommu(): iommu_enable_ppr_log() (PPREn), iommu_enable_ga()
	(GAEn, and GAMEn through the GA mode), iommu_enable_xt() (XTEn,
	IntCapXTEn). It never turns the SMI filter on. R5 uses none of them, so
	a bit the firmware left on would point the unit at a log or an
	interrupt format R5 did not set up: they are cleared, one at a time.
	GTEn stays as it is here; step 7 sets it when the unit has GT.
	On the reference machine the firmware leaves none of them on, so the
	Control value after the start is the same.
*/
static void
clear_unused_features(amd_vi_unit* unit)
{
	set_control_bit(unit, kControlPPREn, false);
	set_control_bit(unit, kControlGAEn, false);
	uint64 control = read64(unit, kRegControl);
	if ((control & kControlGAMEnMask) != 0)
		write64(unit, kRegControl, control & ~kControlGAMEnMask);
	set_control_bit(unit, kControlSmiFEn, false);
	set_control_bit(unit, kControlSmiFLogEn, false);
	set_control_bit(unit, kControlXTEn, false);
	set_control_bit(unit, kControlIntCapXTEn, false);
	if ((unit->efr & kFeatureGTSup) == 0)
		set_control_bit(unit, kControlGTEn, false);
}


//! Section 8.2 step 1 (Linux iommu_disable): the same bits, the same order.
static void
disable_unit(amd_vi_unit* unit)
{
	set_control_bit(unit, kControlCmdBufEn, false);
	set_control_bit(unit, kControlEventIntEn, false);
	set_control_bit(unit, kControlEventLogEn, false);
	set_control_bit(unit, kControlGALogEn, false);
	set_control_bit(unit, kControlGAIntEn, false);
	set_control_bit(unit, kControlPPRLogEn, false);
	set_control_bit(unit, kControlPprIntEn, false);
	set_control_bit(unit, kControlIommuEn, false);
	set_control_bit(unit, kControlIRTCacheDis, false);
}


//	#pragma mark - commands


static status_t
queue_command(amd_vi_unit* unit, const uint32 command[4])
{
	uint32 next = (unit->commandTail + 16) % kRingSize;
	bigtime_t deadline = system_time() + kWaitLimit;
	while ((read32(unit, kRegCommandHead) & kRingOffsetMask) == next) {
		if (system_time() > deadline)
			return B_TIMED_OUT;
		spin(1);
	}

	memcpy(unit->commands + unit->commandTail, command, 16);
	memory_write_barrier();
	unit->commandTail = next;
	write32(unit, kRegCommandTail, next);
	return B_OK;
}


static status_t
completion_wait(amd_vi_unit* unit)
{
	uint64 value = ++unit->semaphoreValue;
	uint32 command[4];
	command[0] = (uint32)(unit->semaphorePhysical & 0xfffffff8) | 0x1;
		// S: store the value when every earlier command is done
	command[1] = (uint32)((unit->semaphorePhysical >> 32) & 0xfffff)
		| (kCommandCompletionWait << 28);
	command[2] = (uint32)value;
	command[3] = (uint32)(value >> 32);

	status_t status = queue_command(unit, command);
	if (status != B_OK)
		return status;

	bigtime_t deadline = system_time() + kWaitLimit;
	while (*unit->semaphore != value) {
		if (system_time() > deadline)
			return B_TIMED_OUT;
		spin(1);
	}
	memory_read_barrier();
	return B_OK;
}


//! Section 8.4: INVALIDATE_IOMMU_ALL, or every DTE and domain 1 without IA.
static status_t
invalidate_all(amd_vi_unit* unit)
{
	uint32 command[4] = {};
	if ((unit->efr & kFeatureIASup) != 0) {
		command[1] = kCommandInvalidateAll << 28;
		status_t status = queue_command(unit, command);
		if (status != B_OK)
			return status;
		return completion_wait(unit);
	}

	for (uint32 id = 0; id < kDeviceIDs; id++) {
		command[0] = id;
		command[1] = kCommandInvalidateDTE << 28;
		command[2] = command[3] = 0;
		status_t status = queue_command(unit, command);
		if (status == B_OK && (id % 256) == 255)
			status = completion_wait(unit);
		if (status != B_OK)
			return status;
	}

	// All pages of domain 1: S 1, PDE 1, the "all pages" address.
	command[0] = 0;
	command[1] = kPassThroughDomain | (kCommandInvalidatePages << 28);
	command[2] = 0xfffff000 | 0x3;
	command[3] = 0x7fffffff;
	status_t status = queue_command(unit, command);
	if (status != B_OK)
		return status;
	return completion_wait(unit);
}


/*!	Round 2: one command on every unit that is on, each followed by a
	COMPLETION_WAIT, so the unit has acted on it when this returns.
	Called with sLock held.
*/
static status_t
send_to_all_units(const uint32 command[4])
{
	status_t result = B_OK;
	for (uint32 i = 0; i < sUnitCount; i++) {
		amd_vi_unit* unit = &sUnits[i];
		if (!unit->on || unit->segment != 0)
			continue;
		status_t status = queue_command(unit, command);
		if (status == B_OK)
			status = completion_wait(unit);
		if (status != B_OK) {
			TRACE_ALWAYS("unit %02x:%02x.%x: command %#" B_PRIx32 " did not "
				"complete: %s\n", unit->deviceID >> 8,
				(unit->deviceID >> 3) & 0x1f, unit->deviceID & 7,
				command[1] >> 28, strerror(status));
			result = status;
		}
	}
	return result;
}


//! INVALIDATE_DEVTAB_ENTRY for one id, on every unit.
static status_t
invalidate_device_entry(uint16 id)
{
	uint32 command[4] = {};
	command[0] = id;
	command[1] = kCommandInvalidateDTE << 28;
	return send_to_all_units(command);
}


/*!	INVALIDATE_IOMMU_PAGES for [address, address + size) of one domain, PDE
	1 (page directory caches too). One page is sent with S 0. More pages
	use S 1: the lowest zero bit from bit 12 up gives the size, so the
	address is the smallest naturally aligned block that holds the range
	(specification, "INVALIDATE_IOMMU_PAGES"); a block of 2^51 or more
	is "all pages". size 0 means all pages.
*/
static status_t
invalidate_domain_pages(uint16 domainID, uint64 address, uint64 size)
{
	uint64 encoded;
	bool sizeBit;
	uint64 start = address & ~(uint64)(B_PAGE_SIZE - 1);
	uint64 end = address + size - 1;
	if (size == 0) {
		encoded = 0x7ffffffffffff000ULL;
		sizeBit = true;
	} else if ((start >> 12) == (end >> 12)) {
		encoded = start;
		sizeBit = false;
	} else {
		int highestDifferent = 63 - __builtin_clzll(start ^ end);
		if (highestDifferent >= 51)
			encoded = 0x7ffffffffffff000ULL;
		else {
			encoded = (start | ((1ULL << highestDifferent) - 1))
				& ~(uint64)(B_PAGE_SIZE - 1);
		}
		sizeBit = true;
	}

	uint32 command[4];
	command[0] = 0;		// PASID 0
	command[1] = domainID | (kCommandInvalidatePages << 28);
	command[2] = (uint32)(encoded & 0xfffff000) | 0x2 | (sizeBit ? 0x1 : 0);
	command[3] = (uint32)(encoded >> 32);
	return send_to_all_units(command);
}


//	#pragma mark - event log


static amd_vi_domain* find_domain(uint16 requester);


static const char*
event_name(uint32 code)
{
	switch (code) {
		case 0x1: return "ILLEGAL_DEV_TABLE_ENTRY";
		case 0x2: return "IO_PAGE_FAULT";
		case 0x3: return "DEV_TAB_HARDWARE_ERROR";
		case 0x4: return "PAGE_TAB_HARDWARE_ERROR";
		case 0x5: return "ILLEGAL_COMMAND_ERROR";
		case 0x6: return "COMMAND_HARDWARE_ERROR";
		case 0x7: return "IOTLB_INV_TIMEOUT";
		case 0x8: return "INVALID_DEVICE_REQUEST";
		case 0x9: return "INVALID_PPR_REQUEST";
		default: return "event";
	}
}


//! Section 8.5. Called with sLock held.
static void
drain_events(amd_vi_unit* unit)
{
	uint32 head = read32(unit, kRegEventHead) & kRingOffsetMask;
	uint32 tail = read32(unit, kRegEventTail) & kRingOffsetMask;
	uint32 printed = 0;
	uint32 skipped = 0;

	while (head != tail) {
		volatile uint32* entry = (volatile uint32*)(unit->events + head);

		// The tail can move before the entry is in memory; wait briefly
		// for a non-zero code, then clear the entry after reading it.
		bigtime_t deadline = system_time() + 100;
		while ((entry[1] >> 28) == 0 && system_time() < deadline)
			spin(1);
		memory_read_barrier();

		uint32 words[4] = { entry[0], entry[1], entry[2], entry[3] };
		uint32 code = words[1] >> 28;
		uint16 id = words[0] & 0xffff;
		uint64 address = words[2] | ((uint64)words[3] << 32);
		unit->eventCount++;

		if (printed < kMaxEventsPerPoll && code == 0x2) {
			// IO_PAGE_FAULT: which device, in which state, which access.
			uint32 flags = (words[1] >> 16) & 0xfff;
			char state[32];
			amd_vi_domain* domain = find_domain(id);
			if (domain != NULL) {
				snprintf(state, sizeof(state), "translated, domain %u",
					domain->id);
			} else {
				strlcpy(state, (sPassThrough[id / 8] & (1 << (id % 8))) != 0
					? "pass-through" : "blocked", sizeof(state));
			}
			const char* reason = (flags & kFaultReservedBit) != 0
				? "reserved bit set in an entry"
				: (flags & kFaultPermission) != 0 ? "not allowed"
				: (flags & kFaultPresent) != 0 ? "present, other cause"
				: "not mapped";
			TRACE_ALWAYS("IO_PAGE_FAULT device %02x:%02x.%x (%s): %s %s "
				"address %#" B_PRIx64 ": %s; domain field %#" B_PRIx32
				", flags %#" B_PRIx32 " [%08" B_PRIx32 " %08" B_PRIx32 " %08"
				B_PRIx32 " %08" B_PRIx32 "]\n", id >> 8, (id >> 3) & 0x1f,
				id & 7, state, (flags & kFaultWrite) != 0 ? "write" : "read",
				(flags & kFaultInterrupt) != 0 ? "interrupt"
					: (flags & kFaultTranslationReq) != 0
						? "translation request" : "to",
				address, reason, words[1] & 0xffff, flags, words[0],
				words[1], words[2], words[3]);
			printed++;
		} else if (printed < kMaxEventsPerPoll) {
			TRACE_ALWAYS("%s (%#" B_PRIx32 ") device %02x:%02x.%x address "
				"%#" B_PRIx64 " flags %#" B_PRIx32 " [%08" B_PRIx32 " %08"
				B_PRIx32 " %08" B_PRIx32 " %08" B_PRIx32 "]\n",
				event_name(code), code, id >> 8, (id >> 3) & 0x1f, id & 7,
				address, (words[1] >> 16) & 0xfff, words[0], words[1],
				words[2], words[3]);
			printed++;
		} else
			skipped++;

		entry[0] = entry[1] = entry[2] = entry[3] = 0;
		head = (head + 16) % kRingSize;
	}

	if (skipped > 0)
		TRACE_ALWAYS("%" B_PRIu32 " more events not printed\n", skipped);
	if (printed > 0 || skipped > 0)
		write32(unit, kRegEventHead, head);

	if ((read32(unit, kRegStatus) & kStatusEventOverflow) != 0) {
		// Linux amd_iommu_restart_event_logging: off, clear, on.
		TRACE_ALWAYS("event log overflow; restarting it\n");
		set_control_bit(unit, kControlEventLogEn, false);
		write32(unit, kRegStatus, kStatusEventOverflow);
		set_control_bit(unit, kControlEventLogEn, true);
	}
}


static void
poll_events(void* /*arg*/, int /*iteration*/)
{
	MutexLocker locker(sLock);
	if (!sStarted)
		return;
	for (uint32 i = 0; i < sUnitCount; i++) {
		if (sUnits[i].on)
			drain_events(&sUnits[i]);
	}
}


//	#pragma mark - IVRS


/*!	The length of the IVHD device entry, from the two top bits of its type
	(ACPI_IVHD_ENTRY_LENGTH: 4, 8, 16 or 32 bytes). The HID entry (type
	F0h) is ACPI_IVRS_DEVICE_HID followed by its UID, UidLength bytes; the
	length bits do not hold for it.
*/
static uint32
entry_size(const uint8* entry, uint32 left)
{
	const ACPI_IVRS_DE_HEADER* header = (const ACPI_IVRS_DE_HEADER*)entry;
	if (header->Type == ACPI_IVRS_TYPE_HID) {
		if (left < sizeof(ACPI_IVRS_DEVICE_HID))
			return 0;
		return sizeof(ACPI_IVRS_DEVICE_HID)
			+ ((const ACPI_IVRS_DEVICE_HID*)entry)->UidLength;
	}
	return 4u << ((header->Type & ACPI_IVHD_ENTRY_LENGTH) >> 6);
}


static void
pass_through(uint16 id)
{
	uint64* dte = sDeviceTable + id * 4;
	dte[0] = kDTEValid | kDTETranslation | kDTEReadAllowed | kDTEWriteAllowed;
		// mode 0: no translation, access by IR and IW
	dte[1] = (dte[1] & ~0xffffULL) | kPassThroughDomain;
	sPassThrough[id / 8] |= 1 << (id % 8);
}


//! The IVHD "DTE setting" byte (Linux set_dev_entry_from_acpi).
static void
apply_setting(uint16 id, uint8 setting)
{
	uint64* dte = sDeviceTable + id * 4;
	if ((setting & ACPI_IVHD_INIT_PASS) != 0)
		dte[2] |= 1ULL << 56;	// INITPass
	if ((setting & ACPI_IVHD_EINT_PASS) != 0)
		dte[2] |= 1ULL << 57;	// EIntPass
	if ((setting & ACPI_IVHD_NMI_PASS) != 0)
		dte[2] |= 1ULL << 58;	// NMIPass
	// SysMgt, bits 105:104
	dte[1] |= (uint64)((setting & ACPI_IVHD_SYSTEM_MGMT) >> 4) << 40;
	if ((setting & ACPI_IVHD_LINT0_PASS) != 0)
		dte[2] |= 1ULL << 62;	// Lint0Pass
	if ((setting & ACPI_IVHD_LINT1_PASS) != 0)
		dte[2] |= 1ULL << 63;	// Lint1Pass
}


//! Round 2: \a id's requests carry \a alias. Neither is translated.
static void
mark_alias(uint16 id, uint16 alias)
{
	if (id == alias)
		return;
	sHasAlias[id / 8] |= 1 << (id % 8);
	sIsAliasTarget[alias / 8] |= 1 << (alias % 8);
}


static void
open_range(uint32 first, uint32 last, uint8 setting)
{
	for (uint32 id = first; id <= last; id++) {
		pass_through(id);
		apply_setting(id, setting);
	}
}


//! Section 8.1: the device entries of the chosen IVHD block.
static void
apply_device_entries(const amd_vi_unit* unit)
{
	const uint8* data = unit->entries;
	uint32 length = unit->entriesLength;
	uint32 offset = 0;

	bool inRange = false;
	uint16 rangeStart = 0;
	uint8 rangeSetting = 0;
	bool rangeAlias = false;
	uint16 rangeAliasID = 0;
	bool unknownLogged = false;

	while (offset + sizeof(ACPI_IVRS_DE_HEADER) <= length) {
		const uint8* entry = data + offset;
		uint32 size = entry_size(entry, length - offset);
		if (size == 0 || offset + size > length) {
			TRACE_ALWAYS("IVHD entry at %#" B_PRIx32 " runs past the block\n",
				offset);
			break;
		}

		const ACPI_IVRS_DE_HEADER* header = (const ACPI_IVRS_DE_HEADER*)entry;
		uint16 id = header->Id;
		uint8 setting = header->DataSetting;

		switch (header->Type) {
			case ACPI_IVRS_TYPE_PAD4:
			case ACPI_IVRS_TYPE_PAD8:
				break;
			case ACPI_IVRS_TYPE_ALL:
				open_range(0, kDeviceIDs - 1, setting);
				break;
			case ACPI_IVRS_TYPE_SELECT:
			case ACPI_IVRS_TYPE_EXT_SELECT:
			case ACPI_IVRS_TYPE_HID:
				pass_through(id);
				apply_setting(id, setting);
				break;
			case ACPI_IVRS_TYPE_START:
			case ACPI_IVRS_TYPE_EXT_START:
				inRange = true;
				rangeStart = id;
				rangeSetting = setting;
				rangeAlias = false;
				break;
			case ACPI_IVRS_TYPE_ALIAS_SELECT:
			{
				uint16 alias = ((const ACPI_IVRS_DEVICE8A*)entry)->UsedId;
				pass_through(id);
				apply_setting(id, setting);
				pass_through(alias);
				apply_setting(alias, setting);
				mark_alias(id, alias);
				break;
			}
			case ACPI_IVRS_TYPE_ALIAS_START:
				inRange = true;
				rangeStart = id;
				rangeSetting = setting;
				rangeAlias = true;
				rangeAliasID = ((const ACPI_IVRS_DEVICE8A*)entry)->UsedId;
				break;
			case ACPI_IVRS_TYPE_END:
				if (!inRange || id < rangeStart) {
					TRACE_ALWAYS("IVHD range end %#x without a start\n", id);
					inRange = false;
					break;
				}
				open_range(rangeStart, id, rangeSetting);
				if (rangeAlias) {
					pass_through(rangeAliasID);
					apply_setting(rangeAliasID, rangeSetting);
					for (uint32 aliased = rangeStart; aliased <= id; aliased++)
						mark_alias(aliased, rangeAliasID);
				}
				inRange = false;
				break;
			case ACPI_IVRS_TYPE_SPECIAL:
				// IOAPIC or HPET: only its DTE setting
				apply_setting(((const ACPI_IVRS_DEVICE8C*)entry)->UsedId,
					setting);
				break;
			default:
				if (!unknownLogged) {
					TRACE_ALWAYS("IVHD entry type %#x skipped\n",
						header->Type);
					unknownLogged = true;
				}
				break;
		}

		offset += size;
	}
}


/*!	Logs an IVMD block and keeps it: in pass-through every device reaches
	the range already; a translated device gets it mapped one to one
	(round 2, section 9).
*/
static void
record_ivmd(const ACPI_IVRS_MEMORY* block)
{
	if (block->Header.Length < sizeof(ACPI_IVRS_MEMORY))
		return;
	TRACE_ALWAYS("IVMD %02xh device %#06x aux %#06x flags %#x range %#"
		B_PRIx64 " + %#" B_PRIx64 "\n", block->Header.Type,
		block->Header.DeviceId, block->AuxData, block->Header.Flags,
		(uint64)block->StartAddress, (uint64)block->MemoryLength);

	if (sIVMDCount == kMaxIVMD) {
		TRACE_ALWAYS("more than %" B_PRIu32 " IVMD blocks; no device with "
			"this one is translated\n", kMaxIVMD);
		// An IVMD that is not kept must not be forgotten: a range that
		// covers every id makes every translation refuse (below).
		sIVMDCount = kMaxIVMD + 1;
		return;
	}
	if (sIVMDCount > kMaxIVMD)
		return;

	amd_vi_ivmd& ivmd = sIVMD[sIVMDCount++];
	ivmd.type = block->Header.Type;
	ivmd.flags = block->Header.Flags;
	ivmd.first = block->Header.DeviceId;
	ivmd.last = block->Header.DeviceId;
	if (ivmd.type == ACPI_IVRS_TYPE_MEMORY1) {
		ivmd.first = 0;
		ivmd.last = kDeviceIDs - 1;
	} else if (ivmd.type == ACPI_IVRS_TYPE_MEMORY3)
		ivmd.last = block->AuxData;
	ivmd.start = block->StartAddress;
	ivmd.length = block->MemoryLength;
}


/*!	Collects the units: for each IOMMU device id the highest IVHD type of
	10h, 11h and 40h (Linux get_highest_supported_ivhd_type).
*/
static status_t
find_units(const ACPI_TABLE_IVRS* table)
{
	uint32 tableLength = table->Header.Length;
	uint32 ivinfo = table->Info;
	TRACE_ALWAYS("IVRS rev %u, %" B_PRIu32 " bytes, IVinfo %#" B_PRIx32
		" (EFRSup %u, DMA remap opt-in %u)\n", table->Header.Revision,
		tableLength, ivinfo, (ivinfo & kIVinfoEFRSup) != 0,
		(ivinfo & kIVinfoDMARemap) != 0);

	sUnitCount = 0;
	sIVMDCount = 0;
	uint32 offset = sizeof(ACPI_TABLE_IVRS);
	while (offset + sizeof(ACPI_IVRS_HEADER) <= tableLength) {
		const ACPI_IVRS_HEADER* block
			= (const ACPI_IVRS_HEADER*)((const uint8*)table + offset);
		uint8 type = block->Type;
		uint16 length = block->Length;
		if (length < sizeof(ACPI_IVRS_HEADER)
			|| offset + length > tableLength) {
			TRACE_ALWAYS("IVRS block at %#" B_PRIx32 " is cut off\n", offset);
			break;
		}

		if (type == ACPI_IVRS_TYPE_MEMORY1 || type == ACPI_IVRS_TYPE_MEMORY2
			|| type == ACPI_IVRS_TYPE_MEMORY3) {
			record_ivmd((const ACPI_IVRS_MEMORY*)block);
		}

		if (type == ACPI_IVRS_TYPE_HARDWARE1
			|| type == ACPI_IVRS_TYPE_HARDWARE2
			|| type == ACPI_IVRS_TYPE_HARDWARE3) {
			// 11h and 40h share the layout of ACPI_IVRS_HARDWARE2.
			uint32 headerLength = type == ACPI_IVRS_TYPE_HARDWARE1
				? sizeof(ACPI_IVRS_HARDWARE1) : sizeof(ACPI_IVRS_HARDWARE2);
			if (length < headerLength) {
				TRACE_ALWAYS("IVHD %02xh at %#" B_PRIx32 " too short\n", type,
					offset);
				offset += length;
				continue;
			}

			const ACPI_IVRS_HARDWARE1* hardware
				= (const ACPI_IVRS_HARDWARE1*)block;
			uint16 deviceID = block->DeviceId;
			uint16 segment = hardware->PciSegmentGroup;

			amd_vi_unit* unit = NULL;
			for (uint32 i = 0; i < sUnitCount; i++) {
				if (sUnits[i].deviceID == deviceID
					&& sUnits[i].segment == segment) {
					unit = &sUnits[i];
					break;
				}
			}
			if (unit == NULL) {
				if (sUnitCount == kMaxUnits) {
					TRACE_ALWAYS("more than %" B_PRIu32 " units; the rest is "
						"left off\n", kMaxUnits);
					offset += length;
					continue;
				}
				unit = &sUnits[sUnitCount++];
				memset(unit, 0, sizeof(*unit));
				unit->mmioArea = -1;
				unit->ringArea = -1;
			} else if (unit->ivhdType >= type) {
				offset += length;
				continue;
			}

			unit->deviceID = deviceID;
			unit->segment = segment;
			unit->ivhdType = type;
			unit->ivhdFlags = block->Flags;
			unit->base = hardware->BaseAddress;
			unit->efr = 0;
			if (type != ACPI_IVRS_TYPE_HARDWARE1
				&& (ivinfo & kIVinfoEFRSup) != 0) {
				unit->efr = ((const ACPI_IVRS_HARDWARE2*)block)
					->EfrRegisterImage;
			}
			unit->entries = (const uint8*)block + headerLength;
			unit->entriesLength = length - headerLength;
		}

		offset += length;
	}

	return sUnitCount > 0 ? B_OK : B_ENTRY_NOT_FOUND;
}


//	#pragma mark - start and stop


static area_id
allocate_contiguous(const char* name, size_t size, phys_addr_t below,
	void** _address, phys_addr_t* _physical)
{
	virtual_address_restrictions virtualRestrictions = {};
	virtualRestrictions.address_specification = B_ANY_KERNEL_ADDRESS;
	physical_address_restrictions physicalRestrictions = {};
	physicalRestrictions.high_address = below;

	area_id area = create_area_etc(B_SYSTEM_TEAM, name, size, B_CONTIGUOUS,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA, 0, 0,
		&virtualRestrictions, &physicalRestrictions, _address);
	if (area < 0)
		return area;

	physical_entry entry;
	if (get_memory_map(*_address, B_PAGE_SIZE, &entry, 1) != B_OK) {
		delete_area(area);
		return B_ERROR;
	}

	memset(*_address, 0, size);
	*_physical = entry.address;
	return area;
}


static void
free_unit(amd_vi_unit* unit)
{
	if (unit->ringArea >= 0)
		delete_area(unit->ringArea);
	unit->ringArea = -1;
	if (unit->mmioArea >= 0)
		delete_area(unit->mmioArea);
	unit->mmioArea = -1;
	unit->mmio = NULL;
}


//	#pragma mark - translation (round 2)


static inline bool
id_bit(const uint8* bitmap, uint16 id)
{
	return (bitmap[id / 8] & (1 << (id % 8))) != 0;
}


static amd_vi_domain*
find_domain(uint16 requester)
{
	for (uint32 i = 0; i < sDomainCount; i++) {
		if (sDomains[i]->requester == requester)
			return sDomains[i];
	}
	return NULL;
}


//! A zeroed 4 KiB table from the domain's chunks. Called with sLock held.
static uint64*
allocate_table(amd_vi_domain* domain, phys_addr_t* _physical)
{
	amd_vi_table_chunk* chunk = domain->chunkCount > 0
		? &domain->chunks[domain->chunkCount - 1] : NULL;
	if (chunk == NULL || chunk->used == kTableChunkPages) {
		if (domain->chunkCount == kMaxTableChunks)
			return NULL;
		chunk = &domain->chunks[domain->chunkCount];
		void* address;
		chunk->area = allocate_contiguous("amd_vi page tables",
			kTableChunkPages * B_PAGE_SIZE, 0, &address, &chunk->physical);
		if (chunk->area < 0)
			return NULL;
		chunk->address = (uint8*)address;
		chunk->used = 0;
		domain->chunkCount++;
	}

	uint32 index = chunk->used++;
	*_physical = chunk->physical + index * B_PAGE_SIZE;
	return (uint64*)(chunk->address + index * B_PAGE_SIZE);
}


//! The kernel address of a table this domain allocated, by its physical one.
static uint64*
table_address(const amd_vi_domain* domain, phys_addr_t physical)
{
	for (uint32 i = 0; i < domain->chunkCount; i++) {
		const amd_vi_table_chunk& chunk = domain->chunks[i];
		if (physical >= chunk.physical
			&& physical < chunk.physical + chunk.used * B_PAGE_SIZE) {
			return (uint64*)(chunk.address + (physical - chunk.physical));
		}
	}
	return NULL;
}


/*!	The level-1 entry for \a address, with the tables above it made when
	\a create is set (a PDE: present, next level, IR, IW, as Linux writes
	them). NULL when a table is missing and not made.
*/
static uint64*
leaf_entry(amd_vi_domain* domain, uint64 address, bool create)
{
	uint64* table = domain->root;
	for (uint32 level = kPageTableLevels; level > 1; level--) {
		uint32 index = (address >> (12 + 9 * (level - 1))) & (kTableEntries - 1);
		uint64 entry = table[index];
		if ((entry & kPTEPresent) == 0) {
			if (!create)
				return NULL;
			phys_addr_t physical;
			uint64* next = allocate_table(domain, &physical);
			if (next == NULL)
				return NULL;
			// The new table is zero before the entry points at it.
			memory_write_barrier();
			entry = physical | ((uint64)(level - 1) << kPTENextLevelShift)
				| kPTEPresent | kPTEReadAllowed | kPTEWriteAllowed;
			table[index] = entry;
		}
		table = table_address(domain, entry & kAddressMask);
		if (table == NULL)
			return NULL;
	}
	return &table[(address >> 12) & (kTableEntries - 1)];
}


static inline bool
iova_page_used(const amd_vi_domain* domain, uint32 page)
{
	return (domain->used[page / 64] & (1ULL << (page % 64))) != 0;
}


static void
set_iova_pages(amd_vi_domain* domain, uint32 first, uint32 count, bool used)
{
	for (uint32 page = first; page < first + count; page++) {
		if (used)
			domain->used[page / 64] |= 1ULL << (page % 64);
		else
			domain->used[page / 64] &= ~(1ULL << (page % 64));
	}
}


/*!	\a count free device pages, starting at a multiple of \a count rounded
	up to a power of two: then the run crosses no boundary of that size or
	larger, as the physical run it maps did not. Next fit from the hint.
*/
static status_t
allocate_iova(amd_vi_domain* domain, uint32 count, uint32* _first)
{
	uint32 align = 1;
	while (align < count)
		align <<= 1;
	if (align > kIOVAPages)
		return B_NO_MEMORY;

	uint32 start = (domain->hint + align - 1) & ~(align - 1);
	for (int pass = 0; pass < 2; pass++) {
		uint32 page = start;
		while (page + count <= kIOVAPages) {
			uint32 taken = kNoPage;
			for (uint32 i = 0; i < count; i++) {
				if (iova_page_used(domain, page + i)) {
					taken = page + i;
					break;
				}
			}
			if (taken == kNoPage) {
				set_iova_pages(domain, page, count, true);
				domain->hint = page + count;
				*_first = page;
				return B_OK;
			}
			page = (taken + align) & ~(align - 1);
		}
		start = 0;
	}
	return B_NO_MEMORY;
}


static bool
ivmd_applies(const amd_vi_ivmd& ivmd, uint16 requester)
{
	return requester >= ivmd.first && requester <= ivmd.last;
}


//! True when [address, address + size) touches an IVMD range of the device.
static bool
overlaps_ivmd(uint16 requester, uint64 address, uint64 size)
{
	for (uint32 i = 0; i < sIVMDCount && i < kMaxIVMD; i++) {
		const amd_vi_ivmd& ivmd = sIVMD[i];
		if (ivmd_applies(ivmd, requester) && address < ivmd.start + ivmd.length
			&& ivmd.start < address + size) {
			return true;
		}
	}
	return false;
}


static void
free_domain(amd_vi_domain* domain)
{
	for (uint32 i = 0; i < domain->chunkCount; i++)
		delete_area(domain->chunks[i].area);
	free(domain->used);
	free(domain);
}


/*!	Section 9: the IVMD ranges the firmware lists for \a domain's
	requester, mapped one to one with the access the IVMD gives (an
	exclusion range: read and write). Linux does the same for a unity map
	of a translated device. Called with sLock held.
*/
static status_t
map_ivmd_ranges(amd_vi_domain* domain)
{
	for (uint32 i = 0; i < sIVMDCount && i < kMaxIVMD; i++) {
		const amd_vi_ivmd& ivmd = sIVMD[i];
		if (!ivmd_applies(ivmd, domain->requester))
			continue;
		if ((ivmd.flags & (ACPI_IVMD_UNITY | ACPI_IVMD_EXCLUSION_RANGE)) == 0)
			continue;

		uint64 first = ivmd.start & ~(uint64)(B_PAGE_SIZE - 1);
		uint64 end = (ivmd.start + ivmd.length + B_PAGE_SIZE - 1)
			& ~(uint64)(B_PAGE_SIZE - 1);
		if (end > kDeviceAddressLimit || end < first) {
			TRACE_ALWAYS("IVMD %#" B_PRIx64 "-%#" B_PRIx64 " is past the "
				"39-bit page table\n", ivmd.start, ivmd.start + ivmd.length);
			return B_NOT_SUPPORTED;
		}

		uint64 access = kPTEReadAllowed | kPTEWriteAllowed;
		if ((ivmd.flags & ACPI_IVMD_EXCLUSION_RANGE) == 0) {
			access = ((ivmd.flags & ACPI_IVMD_READ) != 0 ? kPTEReadAllowed : 0)
				| ((ivmd.flags & ACPI_IVMD_WRITE) != 0 ? kPTEWriteAllowed : 0);
		}

		for (uint64 address = first; address < end; address += B_PAGE_SIZE) {
			uint64* entry = leaf_entry(domain, address, true);
			if (entry == NULL)
				return B_NO_MEMORY;
			*entry = address | kPTEPresent | kPTEForceCoherent | access;
			if (address < kIOVAEnd)
				set_iova_pages(domain, address / B_PAGE_SIZE, 1, true);
		}
		TRACE_ALWAYS("domain %u: IVMD %#" B_PRIx64 "-%#" B_PRIx64 " mapped one "
			"to one\n", domain->id, first, end - 1);
	}
	return B_OK;
}


static status_t
amd_vi_translate_device(uint32 pciDomain, uint8 bus, uint8 device,
	uint8 function)
{
	if (pciDomain != 0 || device > 31 || function > 7)
		return B_BAD_VALUE;
	uint16 requester = (bus << 8) | (device << 3) | function;

	MutexLocker locker(sLock);
	if (!sStarted)
		return B_NOT_ALLOWED;
	if (find_domain(requester) != NULL)
		return B_OK;
	if (!id_bit(sPassThrough, requester)) {
		// Not listed in the IVRS: blocked, and stays blocked.
		return B_NOT_ALLOWED;
	}
	if (id_bit(sHasAlias, requester) || id_bit(sIsAliasTarget, requester)) {
		TRACE_ALWAYS("%02x:%02x.%x shares its entry through an IVRS alias; "
			"not translated\n", bus, device, function);
		return B_NOT_SUPPORTED;
	}
	if (sIVMDCount > kMaxIVMD) {
		// An IVMD was not kept (record_ivmd()): it could be this device's.
		return B_NOT_SUPPORTED;
	}
	if (sDomainCount == kMaxDomains || sNextDomainID == 0)
		return B_NO_MEMORY;
	if (sPCI == NULL
		&& get_module(B_PCI_MODULE_NAME, (module_info**)&sPCI) != B_OK) {
		// Without it the device could not be stopped before the unit
		// turns off at shutdown (stop_units()).
		sPCI = NULL;
		return B_NOT_SUPPORTED;
	}

	amd_vi_domain* domain = (amd_vi_domain*)calloc(1, sizeof(amd_vi_domain));
	if (domain == NULL)
		return B_NO_MEMORY;
	domain->used = (uint64*)calloc(kIOVAPages / 64, sizeof(uint64));
	if (domain->used == NULL) {
		free(domain);
		return B_NO_MEMORY;
	}
	domain->id = sNextDomainID;
	domain->requester = requester;

	// Below kIOVAStart nothing is handed out (page 0 above all).
	set_iova_pages(domain, 0, kIOVAStart / B_PAGE_SIZE, true);
	domain->hint = kIOVAStart / B_PAGE_SIZE;

	domain->root = allocate_table(domain, &domain->rootPhysical);
	status_t status = domain->root != NULL ? B_OK : B_NO_MEMORY;
	if (status == B_OK)
		status = map_ivmd_ranges(domain);
	if (status != B_OK) {
		free_domain(domain);
		return status;
	}
	memory_write_barrier();

	// The entry: domain id first (quadword 1, interrupt bits kept), then
	// quadword 0 in one 64-bit write: V, TV, mode 3, the root, IR, IW
	// (Linux set_dte_entry for a v1 domain). The hardware may read the
	// entry at any time; it sees either the old pass-through entry or the
	// new one, with this domain id either way.
	uint64* entry = sDeviceTable + requester * 4;
	entry[1] = (entry[1] & ~0xffffULL) | domain->id;
	memory_write_barrier();
	entry[0] = kDTEValid | kDTETranslation
		| ((uint64)kPageTableLevels << kDTEModeShift)
		| (domain->rootPhysical & kAddressMask)
		| kDTEReadAllowed | kDTEWriteAllowed;
	memory_write_barrier();

	sDomains[sDomainCount++] = domain;
	sNextDomainID++;
	sPassThrough[requester / 8] &= ~(1 << (requester % 8));

	status = invalidate_device_entry(requester);
	if (status == B_OK)
		status = invalidate_domain_pages(domain->id, 0, 0);
	if (status != B_OK) {
		// The unit did not confirm. The entry stays translated (an empty
		// table blocks the device rather than letting it through).
		TRACE_ALWAYS("%02x:%02x.%x: invalidation after the switch failed: "
			"%s\n", bus, device, function, strerror(status));
		return status;
	}

	TRACE_ALWAYS("%02x:%02x.%x translated: domain %u, page table %#"
		B_PRIxPHYSADDR ", device addresses %#" B_PRIx64 "-%#" B_PRIx64 "\n",
		bus, device, function, domain->id, domain->rootPhysical, kIOVAStart,
		kIOVAEnd - 1);
	return B_OK;
}


//! Clears \a count leaf entries from \a address on; missing tables are fine.
static void
clear_entries(amd_vi_domain* domain, uint64 address, uint32 count)
{
	for (uint32 i = 0; i < count; i++) {
		uint64* entry = leaf_entry(domain, address + (uint64)i * B_PAGE_SIZE,
			false);
		if (entry != NULL)
			*entry = 0;
	}
	memory_write_barrier();
}


static status_t
amd_vi_map(uint32 pciDomain, uint8 bus, uint8 device, uint8 function,
	phys_addr_t physicalAddress, size_t size, uint32 flags,
	generic_addr_t* _deviceAddress)
{
	if (pciDomain != 0 || device > 31 || function > 7 || size == 0
		|| _deviceAddress == NULL
		|| physicalAddress + size < physicalAddress
		|| ((physicalAddress + size - 1) & ~kAddressMask
			& ~(uint64)(B_PAGE_SIZE - 1)) != 0) {
		return B_BAD_VALUE;
	}
	uint16 requester = (bus << 8) | (device << 3) | function;

	uint64 offset = physicalAddress & (B_PAGE_SIZE - 1);
	uint64 pages = (offset + size + B_PAGE_SIZE - 1) / B_PAGE_SIZE;
	if (pages > kIOVAPages / 2)
		return B_BAD_VALUE;

	MutexLocker locker(sLock);
	if (!sStarted)
		return B_NOT_ALLOWED;
	amd_vi_domain* domain = find_domain(requester);
	if (domain == NULL)
		return B_NOT_ALLOWED;

	uint32 first;
	if (allocate_iova(domain, (uint32)pages, &first) != B_OK) {
		TRACE_ALWAYS("%02x:%02x.%x: no device addresses left for %" B_PRIu64
			" pages (%" B_PRIu32 " mappings)\n", bus, device, function, pages,
			domain->mappings);
		return B_NO_MEMORY;
	}

	// The device writes the memory only with B_READ_DEVICE (lock_memory()
	// flags); it may always read it.
	uint64 access = kPTEReadAllowed
		| ((flags & B_READ_DEVICE) != 0 ? kPTEWriteAllowed : 0);
	uint64 address = (uint64)first * B_PAGE_SIZE;
	uint64 physicalPage = physicalAddress - offset;
	status_t status = B_OK;
	uint32 done = 0;
	for (; done < pages; done++) {
		uint64* entry = leaf_entry(domain, address + (uint64)done * B_PAGE_SIZE,
			true);
		if (entry == NULL) {
			status = B_NO_MEMORY;
			break;
		}
		*entry = (physicalPage + (uint64)done * B_PAGE_SIZE) | kPTEPresent
			| kPTEForceCoherent | access;
	}
	memory_write_barrier();

	// The specification lets a unit with NpCache keep "not present"
	// answers; this module does not read the capability (no PCI config
	// access, section 8.8), so a new mapping is invalidated too.
	if (status == B_OK)
		status = invalidate_domain_pages(domain->id, address, pages * B_PAGE_SIZE);

	if (status != B_OK) {
		clear_entries(domain, address, done);
		invalidate_domain_pages(domain->id, address, pages * B_PAGE_SIZE);
		set_iova_pages(domain, first, (uint32)pages, false);
		return status;
	}

	domain->mappings++;
	*_deviceAddress = address + offset;
	return B_OK;
}


static status_t
amd_vi_unmap(uint32 pciDomain, uint8 bus, uint8 device, uint8 function,
	generic_addr_t deviceAddress, size_t size)
{
	if (pciDomain != 0 || device > 31 || function > 7 || size == 0
		|| deviceAddress < kIOVAStart || deviceAddress >= kIOVAEnd
		|| size > kIOVAEnd - deviceAddress) {
		return B_BAD_VALUE;
	}
	uint16 requester = (bus << 8) | (device << 3) | function;

	uint64 offset = deviceAddress & (B_PAGE_SIZE - 1);
	uint64 address = deviceAddress - offset;
	uint32 pages = (uint32)((offset + size + B_PAGE_SIZE - 1) / B_PAGE_SIZE);

	MutexLocker locker(sLock);
	if (!sStarted)
		return B_NOT_ALLOWED;
	amd_vi_domain* domain = find_domain(requester);
	if (domain == NULL)
		return B_NOT_ALLOWED;

	// Only a range this module handed out: every page taken, none of an
	// IVMD range.
	uint32 first = (uint32)(address / B_PAGE_SIZE);
	for (uint32 i = 0; i < pages; i++) {
		if (!iova_page_used(domain, first + i))
			return B_BAD_VALUE;
	}
	if (overlaps_ivmd(requester, address, (uint64)pages * B_PAGE_SIZE))
		return B_BAD_VALUE;

	// Strict: the entries go, the unit forgets them, and only then is the
	// range free for the next map.
	clear_entries(domain, address, pages);
	status_t status = invalidate_domain_pages(domain->id, address,
		(uint64)pages * B_PAGE_SIZE);
	if (status != B_OK) {
		// Not confirmed: the range is not handed out again (it leaks, but
		// no new buffer can be reached through a stale I/O TLB entry).
		TRACE_ALWAYS("%02x:%02x.%x: %#" B_PRIx64 " + %" B_PRIu32 " pages kept "
			"out of use\n", bus, device, function, address, pages);
		return status;
	}

	set_iova_pages(domain, first, pages, false);
	if (domain->mappings > 0)
		domain->mappings--;
	return B_OK;
}


//! Puts back what the firmware left, with IommuEn 0. Only after a failure.
static void
restore_firmware_state(amd_vi_unit* unit)
{
	disable_unit(unit);
	write64(unit, kRegDeviceTableBase, unit->firmwareDeviceTable);
	write64(unit, kRegCommandBufferBase, unit->firmwareCommandBuffer);
	write64(unit, kRegEventLogBase, unit->firmwareEventLog);
}


static status_t
map_unit(amd_vi_unit* unit)
{
	// The IVHD gives the base of the 16 KiB register block (spec: bits
	// 51:14). Zero, unaligned or past 52 bits is a broken table; nothing
	// is mapped.
	if (unit->base == 0 || (unit->base & (kMMIOSize - 1)) != 0
		|| (unit->base >> 52) != 0) {
		TRACE_ALWAYS("unit %02x:%02x.%x: register base %#" B_PRIx64 " in the "
			"IVHD is not valid\n", unit->deviceID >> 8,
			(unit->deviceID >> 3) & 0x1f, unit->deviceID & 7, unit->base);
		return B_BAD_DATA;
	}

	unit->mmioArea = map_physical_memory("amd_vi registers", unit->base,
		kMMIOSize, B_ANY_KERNEL_ADDRESS,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA, (void**)&unit->mmio);
	if (unit->mmioArea < 0)
		return unit->mmioArea;

	uint64 efr = read64(unit, kRegExtendedFeature);
	if (unit->efr == 0)
		unit->efr = efr;
	else if (unit->efr != efr) {
		TRACE_ALWAYS("EFR in the IVHD %#" B_PRIx64 " differs from MMIO %#"
			B_PRIx64 "; using the bits both have\n", unit->efr, efr);
		unit->efr &= efr;
	}

	unit->firmwareControl = read64(unit, kRegControl);
	unit->firmwareDeviceTable = read64(unit, kRegDeviceTableBase);
	unit->firmwareCommandBuffer = read64(unit, kRegCommandBufferBase);
	unit->firmwareEventLog = read64(unit, kRegEventLogBase);
	TRACE_ALWAYS("unit %02x:%02x.%x segment %u at %#" B_PRIx64 ", IVHD %02xh,"
		" flags %#x, EFR %#" B_PRIx64 "\n", unit->deviceID >> 8,
		(unit->deviceID >> 3) & 0x1f, unit->deviceID & 7, unit->segment,
		unit->base, unit->ivhdType, unit->ivhdFlags, unit->efr);
	TRACE_ALWAYS("firmware left control %#" B_PRIx64 ", device table %#"
		B_PRIx64 ", command buffer %#" B_PRIx64 ", event log %#" B_PRIx64
		"\n", unit->firmwareControl, unit->firmwareDeviceTable,
		unit->firmwareCommandBuffer, unit->firmwareEventLog);
	if ((unit->firmwareControl & (1ULL << kControlIommuEn)) != 0)
		TRACE_ALWAYS("the firmware left the IOMMU on; taking it over\n");

	if ((unit->ivhdFlags & kIVHDCoherent) == 0) {
		// Round 2: like Linux (iommu_init_flags), Control.Coherent follows
		// the IVHD flag and the unit starts; Linux flushes no caches for
		// its tables either. QEMU's emulated unit does not set the flag.
		// Round 1 refused such a unit.
		TRACE_ALWAYS("the IVHD does not say Coherent; Control.Coherent stays "
			"0, as in Linux\n");
	}

	// One area for the command buffer, the event log and the completion
	// semaphore: 8 KiB, 8 KiB, one page.
	void* rings;
	phys_addr_t ringsPhysical;
	unit->ringArea = allocate_contiguous("amd_vi rings",
		2 * kRingSize + B_PAGE_SIZE, 0, &rings, &ringsPhysical);
	if (unit->ringArea < 0)
		return unit->ringArea;

	unit->commands = (uint8*)rings;
	unit->commandsPhysical = ringsPhysical;
	unit->events = (uint8*)rings + kRingSize;
	unit->eventsPhysical = ringsPhysical + kRingSize;
	unit->semaphore = (volatile uint64*)((uint8*)rings + 2 * kRingSize);
	unit->semaphorePhysical = ringsPhysical + 2 * kRingSize;
	return B_OK;
}


//! Section 8.2, steps 1 to 10.
static status_t
enable_unit(amd_vi_unit* unit)
{
	// 1. everything off
	disable_unit(unit);
	clear_unused_features(unit);

	// 2. flags from the IVHD, coherent, invalidation time-out 1 s
	set_control_bit(unit, kControlHtTunEn,
		(unit->ivhdFlags & ACPI_IVHD_TT_ENABLE) != 0);
	set_control_bit(unit, kControlPassPW,
		(unit->ivhdFlags & ACPI_IVHD_PASS_PW) != 0);
	set_control_bit(unit, kControlResPassPW,
		(unit->ivhdFlags & ACPI_IVHD_RES_PASS_PW) != 0);
	set_control_bit(unit, kControlIsoc, (unit->ivhdFlags & ACPI_IVHD_ISOC) != 0);
	set_control_bit(unit, kControlCoherent,
		(unit->ivhdFlags & kIVHDCoherent) != 0);
	uint64 control = read64(unit, kRegControl);
	control = (control & ~kControlInvTimeOutMask)
		| (kInvTimeOut1s << kControlInvTimeOutShift);
	write64(unit, kRegControl, control);

	// 3. device table (replaces the firmware's base)
	write64(unit, kRegDeviceTableBase,
		sDeviceTablePhysical | ((kDeviceTableSize >> 12) - 1));

	// 4. command buffer
	write64(unit, kRegCommandBufferBase,
		unit->commandsPhysical | kRingLengthField);
	set_control_bit(unit, kControlCmdBufEn, false);
	write32(unit, kRegCommandHead, 0);
	write32(unit, kRegCommandTail, 0);
	unit->commandTail = 0;
	set_control_bit(unit, kControlCmdBufEn, true);

	// 5. event log; an overflow the firmware left (write 1 to clear)
	// would stop the log from the first entry
	write64(unit, kRegEventLogBase, unit->eventsPhysical | kRingLengthField);
	write32(unit, kRegEventHead, 0);
	write32(unit, kRegEventTail, 0);
	if ((read32(unit, kRegStatus) & kStatusEventOverflow) != 0) {
		TRACE_ALWAYS("clearing an event log overflow the firmware left\n");
		write32(unit, kRegStatus, kStatusEventOverflow);
	}
	set_control_bit(unit, kControlEventLogEn, true);

	// 6. exclusion range: not written; a stale one is cleared
	uint64 exclusion = read64(unit, kRegExclusionBase);
	if ((exclusion & 1) != 0) {
		TRACE_ALWAYS("clearing an exclusion range the firmware left: %#"
			B_PRIx64 "-%#" B_PRIx64 "\n", exclusion,
			read64(unit, kRegExclusionLimit));
		write64(unit, kRegExclusionBase, 0);
		write64(unit, kRegExclusionLimit, 0);
	}

	// 7. guest translation, as Linux does when the unit has it
	if ((unit->efr & kFeatureGTSup) != 0)
		set_control_bit(unit, kControlGTEn, true);

	// 8. interrupt remapping, x2APIC and vAPIC: a later round

	// 9. on
	set_control_bit(unit, kControlIommuEn, true);
	unit->on = true;

	// 10. drop anything cached from before
	status_t status = invalidate_all(unit);
	if (status != B_OK) {
		TRACE_ALWAYS("invalidation did not complete: %s\n", strerror(status));
		return status;
	}

	TRACE_ALWAYS("unit %02x:%02x.%x on: control %#" B_PRIx64 " status %#"
		B_PRIx32 ", device table %#" B_PRIx64 ", command buffer %#" B_PRIx64
		" (head %#" B_PRIx32 " tail %#" B_PRIx32 "), event log %#" B_PRIx64
		"\n", unit->deviceID >> 8, (unit->deviceID >> 3) & 0x1f,
		unit->deviceID & 7, read64(unit, kRegControl),
		read32(unit, kRegStatus), read64(unit, kRegDeviceTableBase),
		read64(unit, kRegCommandBufferBase),
		read32(unit, kRegCommandHead) & kRingOffsetMask,
		read32(unit, kRegCommandTail) & kRingOffsetMask,
		read64(unit, kRegEventLogBase));
	return B_OK;
}


static void
stop_units(bool shutdown)
{
	if (sDaemonRegistered) {
		unregister_kernel_daemon(poll_events, NULL);
		sDaemonRegistered = false;
	}

	MutexLocker locker(sLock);
	if (!sStarted)
		return;

	// Section 9: once IommuEn is 0 a translated device's addresses are
	// taken as physical ones. Linux stops every device in its shutdown
	// callbacks first; R5 drivers are not stopped, so the bus master bit
	// of every translated device goes off before the unit does. Pass-
	// through devices use physical addresses already and keep running.
	for (uint32 i = 0; sPCI != NULL && i < sDomainCount; i++) {
		uint16 id = sDomains[i]->requester;
		uint8 bus = id >> 8, device = (id >> 3) & 0x1f, function = id & 7;
		uint32 command = sPCI->read_pci_config(bus, device, function,
			PCI_command, 2);
		sPCI->write_pci_config(bus, device, function, PCI_command, 2,
			command & ~(uint32)PCI_command_master);
		TRACE_ALWAYS("%02x:%02x.%x (domain %u): bus master off before the "
			"IOMMU, %" B_PRIu32 " mappings left\n", bus, device, function,
			sDomains[i]->id, sDomains[i]->mappings);
	}

	for (uint32 i = 0; i < sUnitCount; i++) {
		amd_vi_unit* unit = &sUnits[i];
		if (!unit->on)
			continue;
		drain_events(unit);
		disable_unit(unit);
		unit->on = false;
		TRACE_ALWAYS("unit %02x:%02x.%x off%s: control %#" B_PRIx64
			" status %#" B_PRIx32 ", %" B_PRIu64 " events\n",
			unit->deviceID >> 8, (unit->deviceID >> 3) & 0x1f,
			unit->deviceID & 7, shutdown ? " at shutdown" : "",
			read64(unit, kRegControl), read32(unit, kRegStatus),
			unit->eventCount);
	}
	sStarted = false;
}


static void
shutdown_hook(bool reboot, void* /*cookie*/)
{
	r5_shutdown_trail(reboot ? "amd_vi stop reboot=1" : "amd_vi stop reboot=0",
		false);
	stop_units(true);
}


/*!	A sleep takes the registers of the units away, and nothing sets them up
	again: a translated device would then write to any address.
*/
static status_t
sleep_check(void* /*cookie*/, char* reason, size_t size)
{
	if (!sStarted)
		return B_OK;
	r5_sleep_refuse(reason, size, "the IOMMU is on and cannot sleep yet");
	return B_NOT_SUPPORTED;
}


static void
free_tables()
{
	for (uint32 i = 0; i < sUnitCount; i++)
		free_unit(&sUnits[i]);
	sUnitCount = 0;
	if (sDeviceTableArea >= 0)
		delete_area(sDeviceTableArea);
	sDeviceTableArea = -1;
	sDeviceTable = NULL;
	memset(sPassThrough, 0, sizeof(sPassThrough));

	for (uint32 i = 0; i < sDomainCount; i++)
		free_domain(sDomains[i]);
	sDomainCount = 0;
	sNextDomainID = kFirstTranslatedDomain;
	memset(sHasAlias, 0, sizeof(sHasAlias));
	memset(sIsAliasTarget, 0, sizeof(sIsAliasTarget));
	sIVMDCount = 0;
}


static status_t
amd_vi_start()
{
	acpi_module_info* acpi;
	if (get_module(B_ACPI_MODULE_NAME, (module_info**)&acpi) != B_OK)
		return B_ENTRY_NOT_FOUND;

	void* tableHeader = NULL;
	status_t status = acpi->get_table(ACPI_SIG_IVRS, 0, &tableHeader);
	if (status != B_OK || tableHeader == NULL) {
		put_module(B_ACPI_MODULE_NAME);
		return B_ENTRY_NOT_FOUND;
	}

	// ACPICA checked the checksum when it installed the table.
	const ACPI_TABLE_IVRS* table = (const ACPI_TABLE_IVRS*)tableHeader;
	if (table->Header.Length < sizeof(ACPI_TABLE_IVRS)) {
		TRACE_ALWAYS("IVRS too short (%" B_PRIu32 " bytes)\n",
			(uint32)table->Header.Length);
		put_module(B_ACPI_MODULE_NAME);
		return B_BAD_DATA;
	}

	MutexLocker locker(sLock);

	status = find_units(table);
	if (status != B_OK) {
		put_module(B_ACPI_MODULE_NAME);
		return status;
	}

	void* deviceTable;
	sDeviceTableArea = allocate_contiguous("amd_vi device table",
		kDeviceTableSize, (phys_addr_t)1 << 32, &deviceTable,
		&sDeviceTablePhysical);
	if (sDeviceTableArea < 0) {
		status = sDeviceTableArea;
		sDeviceTableArea = -1;
		sUnitCount = 0;
		put_module(B_ACPI_MODULE_NAME);
		return status;
	}
	sDeviceTable = (uint64*)deviceTable;

	// Every id blocked for DMA first (Linux init_device_table_dma), then
	// the ids the IVHD entries name opened one to one.
	for (uint32 id = 0; id < kDeviceIDs; id++)
		sDeviceTable[id * 4] = kDTEValid | kDTETranslation;

	uint32 segmentZeroUnits = 0;
	for (uint32 i = 0; i < sUnitCount; i++) {
		if (sUnits[i].segment != 0) {
			TRACE_ALWAYS("unit on PCI segment %u is left off (round 1 has "
				"segment 0 only)\n", sUnits[i].segment);
			continue;
		}
		apply_device_entries(&sUnits[i]);
		segmentZeroUnits++;
	}

	uint32 open = 0;
	for (uint32 i = 0; i < sizeof(sPassThrough); i++)
		open += __builtin_popcount(sPassThrough[i]);
	TRACE_ALWAYS("device table %#" B_PRIxPHYSADDR ": %" B_PRIu32 " ids "
		"pass-through, %" B_PRIu32 " blocked\n", sDeviceTablePhysical, open,
		kDeviceIDs - open);

	// The table is complete before any unit is on.
	memory_write_barrier();

	// The IVRS is not needed past this point.
	put_module(B_ACPI_MODULE_NAME);
	table = NULL;
	for (uint32 i = 0; i < sUnitCount; i++) {
		sUnits[i].entries = NULL;
		sUnits[i].entriesLength = 0;
	}

	status = segmentZeroUnits > 0 ? B_OK : B_ENTRY_NOT_FOUND;
	for (uint32 i = 0; status == B_OK && i < sUnitCount; i++) {
		amd_vi_unit* unit = &sUnits[i];
		if (unit->segment != 0)
			continue;
		status = map_unit(unit);
		if (status == B_OK)
			status = enable_unit(unit);
	}

	if (status != B_OK) {
		for (uint32 i = 0; i < sUnitCount; i++) {
			amd_vi_unit* unit = &sUnits[i];
			if (unit->mmio != NULL && unit->segment == 0)
				restore_firmware_state(unit);
			unit->on = false;
		}
		free_tables();
		return status;
	}

	sStarted = true;
	locker.Unlock();

	if (register_kernel_daemon(poll_events, NULL, 10) == B_OK) {
		sDaemonRegistered = true;
		TRACE_ALWAYS("event log poller started, once a second\n");
	} else
		TRACE_ALWAYS("no event log poller; faults show only at shutdown\n");

	if (r5_register_shutdown_hook(shutdown_hook, NULL) == B_OK)
		sHookRegistered = true;
	else
		TRACE_ALWAYS("no shutdown hook; the IOMMU stays on at shutdown\n");

	if (r5_register_sleep_check(&sleep_check, NULL) != B_OK)
		TRACE_ALWAYS("no sleep check; do not let the computer sleep\n");

	return B_OK;
}


static void
amd_vi_stop()
{
	if (sHookRegistered) {
		r5_unregister_shutdown_hook(shutdown_hook, NULL);
		sHookRegistered = false;
	}
	r5_unregister_sleep_check(&sleep_check, NULL);
	stop_units(false);

	MutexLocker locker(sLock);
	free_tables();
	if (sPCI != NULL) {
		put_module(B_PCI_MODULE_NAME);
		sPCI = NULL;
	}
}


static uint32
amd_vi_device_mode(uint32 domain, uint8 bus, uint8 device, uint8 function)
{
	if (!sStarted || domain != 0 || device > 31 || function > 7)
		return B_DMA_NO_IOMMU;

	uint16 id = (bus << 8) | (device << 3) | function;
	if ((sPassThrough[id / 8] & (1 << (id % 8))) != 0)
		return B_DMA_PASS_THROUGH;

	// Translated (round 2), or not in the IVRS: the unit blocks its DMA,
	// and map() says B_NOT_ALLOWED rather than hand out an address that
	// faults.
	return B_DMA_TRANSLATED;
}


static status_t
std_ops(int32 op, ...)
{
	switch (op) {
		case B_MODULE_INIT:
		case B_MODULE_UNINIT:
			return B_OK;
		default:
			return B_ERROR;
	}
}


static r5_iommu_module_info sAMDViModule = {
	{
		R5_IOMMU_AMD_VI_MODULE_NAME,
		B_KEEP_LOADED,
		std_ops
	},

	"amd_vi",
	amd_vi_start,
	amd_vi_stop,
	amd_vi_device_mode,
	amd_vi_translate_device,
	amd_vi_map,
	amd_vi_unmap,
};


module_info* modules[] = {
	(module_info*)&sAMDViModule,
	NULL
};
