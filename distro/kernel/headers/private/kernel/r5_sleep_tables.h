/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What S0ix reads from the firmware's tables, apart from the kernel so that
 * scripts/test-sleep-order.sh can test it: the counters of the LPIT table, and
 * where a device has its registers and its interrupt (_CRS).
 */
#ifndef _KERNEL_R5_SLEEP_TABLES_H
#define _KERNEL_R5_SLEEP_TABLES_H


#include <SupportDefs.h>

#include <string.h>


template<typename Value>
static inline Value
r5_table_value(const uint8* data)
{
	Value value;
	memcpy(&value, data, sizeof(value));
	return value;
}


//	#pragma mark - counters


/*!	A counter that only goes on while the computer is in a deep state. In a
	register of the processor (MSR), or in memory.
*/
struct r5_residency_counter {
	bool	exists;
	bool	in_memory;
	uint8	bits;
	uint64	address;
	uint64	frequency;
		// 0: as fast as the TSC
};


/*!	The LPIT table ("Intel Low Power S0 Idle") has an entry for each idle state,
	with the counter of the time in it. The one in a register of the processor
	is for all its cores, the one in memory for the whole chipset.
*/
static inline void
r5_parse_lpit(const uint8* table, size_t length, r5_residency_counter& processor,
	r5_residency_counter& chipset)
{
	const size_t kHeader = 36, kEntry = 56;
	memset(&processor, 0, sizeof(processor));
	memset(&chipset, 0, sizeof(chipset));

	size_t offset = kHeader;
	while (offset + kEntry <= length) {
		const uint8* entry = table + offset;
		const uint32 type = r5_table_value<uint32>(entry);
		const uint32 size = r5_table_value<uint32>(entry + 4);
		const uint32 flags = r5_table_value<uint32>(entry + 12);
		if (size < kEntry)
			break;
		offset += size;
		if (type != 0 || (flags & 3) != 0)
			continue;
				// not a native one, turned off, or without a counter

		const uint8* address = entry + 36;
		r5_residency_counter counter = { true, address[0] == 0, address[1],
			r5_table_value<uint64>(address + 4),
			r5_table_value<uint64>(entry + 48) };
		if (counter.address == 0
			|| (counter.bits != 32 && counter.bits != 64)) {
			continue;
		}
		if (address[0] == 0x7f && !processor.exists)
			processor = counter;
		else if (address[0] == 0 && counter.frequency != 0 && !chipset.exists)
			chipset = counter;
	}
}


/*!	How long the counter ran, in microseconds. A counter of 32 bits can have
	gone through 0 once. \a tscPerSecond: for one that runs like the TSC.
*/
static inline bigtime_t
r5_residency_time(const r5_residency_counter& counter, uint64 before,
	uint64 after, uint64 tscPerSecond)
{
	uint64 ticks = after - before;
	if (counter.bits == 32)
		ticks &= 0xffffffff;
	const uint64 frequency = counter.frequency != 0 ? counter.frequency
		: tscPerSecond;
	if (frequency == 0)
		return -1;
	return ticks / frequency * 1000000
		+ ticks % frequency * 1000000 / frequency;
}


//	#pragma mark - the resources of a device


struct r5_device_resources {
	int32	interrupt;
		// -1 when it has none
	bool	level_triggered;
	bool	low_active;
	uint32	memory;
	uint32	memory_size;
};


/*!	The first interrupt and the first fixed memory of a _CRS, as the firmware
	gives it (ACPI 6.5, 6.4): the extended interrupt descriptor and the fixed
	memory descriptor of 32 bits.
*/
static inline void
r5_parse_resources(const uint8* data, size_t length,
	r5_device_resources& resources)
{
	memset(&resources, 0, sizeof(resources));
	resources.interrupt = -1;

	size_t offset = 0;
	while (offset < length) {
		const uint8 tag = data[offset];
		const size_t header = (tag & 0x80) != 0 ? 3 : 1;
		if (offset + header > length || tag == 0x79)
			break;
				// 0x79 is the end
		const size_t size = header == 3
			? r5_table_value<uint16>(data + offset + 1) : tag & 7;
		const uint8* content = data + offset + header;
		offset += header + size;
		if (offset > length)
			break;

		if (tag == 0x89 && size >= 6 && content[1] >= 1
			&& resources.interrupt < 0) {
			resources.interrupt = r5_table_value<uint32>(content + 2);
			resources.level_triggered = (content[0] & 2) == 0;
			resources.low_active = (content[0] & 4) != 0;
		} else if (tag == 0x86 && size >= 9 && resources.memory_size == 0) {
			resources.memory = r5_table_value<uint32>(content + 1);
			resources.memory_size = r5_table_value<uint32>(content + 5);
		}
	}
}


#endif	/* _KERNEL_R5_SLEEP_TABLES_H */
