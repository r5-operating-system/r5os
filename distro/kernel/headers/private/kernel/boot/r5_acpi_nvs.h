/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef KERNEL_BOOT_R5_ACPI_NVS_H
#define KERNEL_BOOT_R5_ACPI_NVS_H


/*!	The ACPI NVS memory: where the firmware keeps what it needs across a sleep
	(docs/POWER.md, section 6). Some older firmware loses it in S3, so the
	kernel keeps a copy.

	The boot loader reads the ranges from the memory map (UEFI, or INT 15h
	E820). Through UEFI the block is in kernel_args memory, and its physical
	address is in the boot volume message under R5_ACPI_NVS_ADDRESS_KEY: the
	final memory map comes after that message is closed. The BIOS loader has
	the map before, and puts the block itself in the message, under
	R5_ACPI_NVS_DATA_KEY. The kernel publishes it as R5_ACPI_NVS_BOOT_ITEM. An
	older loader has neither key.

	Shared with scripts/sleep-host/sleep_order_test.cpp.
*/


#include <SupportDefs.h>

#include <string.h>


#define R5_ACPI_NVS_ADDRESS_KEY	"r5 acpi nvs address"
#define R5_ACPI_NVS_DATA_KEY	"r5 acpi nvs"
#define R5_ACPI_NVS_BOOT_ITEM	"R5_ACPI_NVS"
#define R5_ACPI_NVS_MAGIC		0x72356e76	// 'r5nv'
#define R5_ACPI_NVS_MAX_RANGES	32

#define R5_ACPI_NVS_LAST_YEAR	2011
	// For firmware from 2012 on it is left alone, as in Linux: ACPI does not
	// ask for it in S3, and on some computers it does not work
	// (drivers/acpi/sleep.c, acpi_sleep_dmi_check()).


typedef struct r5_acpi_nvs_args {
	uint32	magic;
		// 0 until the loader filled it in
	uint32	count;
	uint32	left_out;
		// ranges that did not fit
	uint32	_reserved;
	struct {
		uint64	start;
		uint64	size;
	} ranges[R5_ACPI_NVS_MAX_RANGES];
} r5_acpi_nvs_args;


/*!	For the boot loader. Ranges that touch become one. */
static inline void
r5_acpi_nvs_add(r5_acpi_nvs_args* args, uint64 start, uint64 size)
{
	if (size == 0)
		return;
	for (uint32 i = 0; i < args->count; i++) {
		if (args->ranges[i].start + args->ranges[i].size == start) {
			args->ranges[i].size += size;
			return;
		}
		if (start + size == args->ranges[i].start) {
			args->ranges[i].start = start;
			args->ranges[i].size += size;
			return;
		}
	}
	if (args->count == R5_ACPI_NVS_MAX_RANGES) {
		args->left_out++;
		return;
	}
	args->ranges[args->count].start = start;
	args->ranges[args->count].size = size;
	args->count++;
}


/*!	Whether every range is known and lies below \a limit. \a _size is the size
	of all of them together.
*/
static inline bool
r5_acpi_nvs_is_complete(const r5_acpi_nvs_args* args, uint64 limit,
	uint64* _size)
{
	*_size = 0;
	if (args == NULL || args->magic != R5_ACPI_NVS_MAGIC
		|| args->count > R5_ACPI_NVS_MAX_RANGES || args->left_out != 0) {
		return false;
	}
	for (uint32 i = 0; i < args->count; i++) {
		if (args->ranges[i].start >= limit
			|| args->ranges[i].size > limit - args->ranges[i].start) {
			return false;
		}
		*_size += args->ranges[i].size;
	}
	return true;
}


/*!	The year in the release date of the firmware, "mm/dd/yyyy" or "mm/dd/yy"
	(SMBIOS, type 0). 0 when there is none.
*/
static inline int32
r5_firmware_year(const char* date)
{
	const char* text = date != NULL ? strrchr(date, '/') : NULL;
	if (text == NULL)
		return 0;
	int32 year = 0;
	int32 digits = 0;
	for (text++; *text >= '0' && *text <= '9' && digits < 4; text++) {
		year = year * 10 + *text - '0';
		digits++;
	}
	if (digits == 4)
		return year;
	if (digits != 2)
		return 0;
	// ACPI is from 1996
	return year >= 96 ? 1900 + year : 2000 + year;
}


#endif	/* KERNEL_BOOT_R5_ACPI_NVS_H */
