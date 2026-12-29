/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the firmware of the computer tells a driver through ACPI (linux/acpi.h):
 * its tables, of which amdgpu reads the one with the BIOS of a card. Methods of
 * the firmware are not called: no device has a handle, and a driver that finds
 * none does without.
 */
#ifndef R5_ACPI_H
#define R5_ACPI_H


typedef u32 acpi_status;
typedef size_t acpi_size;
typedef void* acpi_handle;

#define AE_OK			0
#define AE_NOT_FOUND		5
#define ACPI_SUCCESS(status)	((status) == AE_OK)
#define ACPI_FAILURE(status)	((status) != AE_OK)
#define acpi_format_exception(status) \
	((status) == AE_OK ? "no error" : "not found")

/* what every table begins with, as the ACPI specification has it */
struct acpi_table_header {
	char signature[4];
	u32 length;
	u8 revision;
	u8 checksum;
	char oem_id[6];
	char oem_table_id[8];
	u32 oem_revision;
	char asl_compiler_id[4];
	u32 asl_compiler_revision;
};

/* The first one has the number 1. The table stays where it is. */
acpi_status acpi_get_table(const char* signature, u32 instance,
	struct acpi_table_header** _table);
#define acpi_put_table(table)	((void)(table))


/* #pragma mark - methods */

#define ACPI_TYPE_INTEGER	1
#define ACPI_TYPE_STRING	2
#define ACPI_TYPE_BUFFER	3
#define ACPI_TYPE_PACKAGE	4
union acpi_object {
	u32 type;
	struct {
		u32 type;
		u64 value;
	} integer;
	struct {
		u32 type;
		u32 length;
		u8* pointer;
	} buffer;
	struct {
		u32 type;
		u32 count;
		union acpi_object* elements;
	} package;
};
struct acpi_object_list {
	u32 count;
	union acpi_object* pointer;
};
struct acpi_buffer {
	acpi_size length;
	void* pointer;
};
#define ACPI_ALLOCATE_BUFFER	((acpi_size)-1)

#define ACPI_COMPANION(device)	((void)(device), (struct acpi_device*)NULL)
#define ACPI_HANDLE(device)	((void)(device), (acpi_handle)NULL)
#define acpi_get_handle(parent, path, _handle) \
	((void)(parent), *(_handle) = NULL, (acpi_status)AE_NOT_FOUND)
#define acpi_evaluate_object(handle, path, parameters, result) \
	((void)(handle), (void)(parameters), (void)(result), \
		(acpi_status)AE_NOT_FOUND)


#endif	/* R5_ACPI_H */
