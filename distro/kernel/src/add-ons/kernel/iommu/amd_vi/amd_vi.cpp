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
*/


#include <r5_iommu.h>

#include <DMA.h>

#include <new>
#include <stdlib.h>
#include <string.h>

#include <ACPI.h>
#include <KernelExport.h>

#include <lock.h>
#include <r5_shutdown.h>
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


//	#pragma mark - event log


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

		if (printed < kMaxEventsPerPoll) {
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


static void
log_ivmd(const ACPI_IVRS_MEMORY* block)
{
	if (block->Header.Length < sizeof(ACPI_IVRS_MEMORY))
		return;
	TRACE_ALWAYS("IVMD %02xh device %#06x flags %#x range %#" B_PRIx64
		" + %#" B_PRIx64 " (pass-through reaches it already)\n",
		block->Header.Type, block->Header.DeviceId, block->Header.Flags,
		(uint64)block->StartAddress, (uint64)block->MemoryLength);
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
			log_ivmd((const ACPI_IVRS_MEMORY*)block);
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
		// The tables would need cache flushes; no such unit is known yet.
		TRACE_ALWAYS("unit is not coherent; not supported in round 1\n");
		return B_NOT_SUPPORTED;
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
	set_control_bit(unit, kControlCoherent, true);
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

	if (register_kernel_daemon(poll_events, NULL, 10) == B_OK)
		sDaemonRegistered = true;
	else
		TRACE_ALWAYS("no event log poller; faults show only at shutdown\n");

	if (r5_register_shutdown_hook(shutdown_hook, NULL) == B_OK)
		sHookRegistered = true;
	else
		TRACE_ALWAYS("no shutdown hook; the IOMMU stays on at shutdown\n");

	return B_OK;
}


static void
amd_vi_stop()
{
	if (sHookRegistered) {
		r5_unregister_shutdown_hook(shutdown_hook, NULL);
		sHookRegistered = false;
	}
	stop_units(false);

	MutexLocker locker(sLock);
	free_tables();
}


static uint32
amd_vi_device_mode(uint32 domain, uint8 bus, uint8 device, uint8 function)
{
	if (!sStarted || domain != 0 || device > 31 || function > 7)
		return B_DMA_NO_IOMMU;

	uint16 id = (bus << 8) | (device << 3) | function;
	if ((sPassThrough[id / 8] & (1 << (id % 8))) != 0)
		return B_DMA_PASS_THROUGH;

	// Not in the IVRS: the unit blocks its DMA. The layer refuses such a
	// device rather than hand out an address that faults.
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
};


module_info* modules[] = {
	(module_info*)&sAMDViModule,
	NULL
};
