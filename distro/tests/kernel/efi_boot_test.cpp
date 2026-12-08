/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Test program for the firmware boot entry (docs/EFI-RUNTIME.md, "Boot
 * variables from userland"; scripts/efi-boot-root.sh). Not in the image;
 * scripts/build-stability-tests.sh builds it. Run as uid 0.
 *
 *   efi_boot_test list            BootCurrent, BootNext, BootOrder and
 *                                 every Boot#### with its description, in
 *                                 the style of efibootmgr -v
 *   efi_boot_test esp             the FAT partitions on the disks, one
 *                                 device path per line
 *   efi_boot_test add PART [LDR]  r5_efi_add_boot_entry(); prints "number
 *                                 XXXX"
 *   efi_boot_test next XXXX       r5_efi_set_boot_next() (hex)
 *   efi_boot_test refused         writes that /dev/misc/efi_vars must
 *                                 refuse; prints one line each
 */


#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <DiskDeviceTypes.h>
#include <DiskDeviceVisitor.h>
#include <Partition.h>
#include <Path.h>
#include <R5Admin.h>

#include <r5_efi_vars.h>

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>


static const efi_vendor_guid kGlobalVariableGuid = { 0x8be4df61, 0x93ca,
	0x11d2, { 0xaa, 0x0d, 0x00, 0xe0, 0x98, 0x03, 0x2b, 0x8c } };


static status_t
get_variable(int fd, const char* name, uint8* buffer, uint32* _size)
{
	r5_efi_vars_request request;
	memset(&request, 0, sizeof(request));
	request.size = sizeof(request);
	strlcpy(request.name, name, sizeof(request.name));
	request.vendor = kGlobalVariableGuid;
	request.data = buffer;
	request.data_size = *_size;
	if (ioctl(fd, R5_EFI_VARS_GET, &request, sizeof(request)) != 0)
		return errno;
	*_size = request.data_size;
	return B_OK;
}


static void
print_hex(const uint8* data, uint32 size)
{
	for (uint32 i = 0; i < size; i++)
		printf("%02x", data[i]);
}


static int
list()
{
	int fd = open(R5_EFI_VARS_DEVICE, O_RDWR);
	if (fd < 0) {
		printf("open %s: %s\n", R5_EFI_VARS_DEVICE, strerror(errno));
		return 1;
	}

	uint8 buffer[4096];
	uint32 size;
	const char* single[] = { "BootCurrent", "BootNext", "Timeout", NULL };
	for (int i = 0; single[i] != NULL; i++) {
		size = sizeof(buffer);
		status_t status = get_variable(fd, single[i], buffer, &size);
		if (status == B_OK && size == 2)
			printf("%s: %04X\n", single[i], buffer[0] | (buffer[1] << 8));
		else
			printf("%s: %s\n", single[i], strerror(status));
	}

	size = sizeof(buffer);
	status_t status = get_variable(fd, "BootOrder", buffer, &size);
	printf("BootOrder:");
	if (status == B_OK) {
		for (uint32 i = 0; i + 1 < size; i += 2) {
			printf("%s%04X", i == 0 ? " " : ",",
				buffer[i] | (buffer[i + 1] << 8));
		}
		printf("\n");
	} else
		printf(" %s\n", strerror(status));

	// Every Boot####, in name order of the firmware.
	r5_efi_vars_request request;
	memset(&request, 0, sizeof(request));
	request.size = sizeof(request);
	int count = 0;
	while (ioctl(fd, R5_EFI_VARS_NEXT_NAME, &request, sizeof(request)) == 0) {
		count++;
		if (memcmp(&request.vendor, &kGlobalVariableGuid,
				sizeof(efi_vendor_guid)) != 0
			|| strncmp(request.name, "Boot", 4) != 0
			|| strlen(request.name) != 8
			|| strspn(request.name + 4, "0123456789ABCDEF") != 4) {
			continue;
		}
		size = sizeof(buffer);
		status = get_variable(fd, request.name, buffer, &size);
		if (status != B_OK || size < 6) {
			printf("%s: %s\n", request.name, strerror(status));
			continue;
		}
		uint32 attributes = buffer[0] | (buffer[1] << 8) | (buffer[2] << 16)
			| ((uint32)buffer[3] << 24);
		uint32 listSize = buffer[4] | (buffer[5] << 8);
		printf("%s%s ", request.name, (attributes & 1) != 0 ? "*" : " ");
		uint32 offset = 6;
		while (offset + 1 < size) {
			uint16 c = buffer[offset] | (buffer[offset + 1] << 8);
			offset += 2;
			if (c == 0)
				break;
			putchar(c < 0x80 ? c : '?');
		}
		printf("\t");
		if (offset + listSize <= size)
			print_hex(buffer + offset, listSize);
		printf("\n");
	}
	printf("variables: %d\n", count);
	close(fd);
	return 0;
}


class FatVisitor : public BDiskDeviceVisitor {
public:
	virtual bool Visit(BDiskDevice* device) { return false; }

	virtual bool Visit(BPartition* partition, int32 level)
	{
		const char* type = partition->ContentType();
		if (type != NULL && strstr(type, "FAT") != NULL) {
			BPath path;
			if (partition->GetPath(&path) == B_OK)
				printf("%s\n", path.Path());
		}
		return false;
	}
};


static int
esp()
{
	BDiskDeviceRoster roster;
	FatVisitor visitor;
	roster.VisitEachPartition(&visitor);
	return 0;
}


static int
refused()
{
	int fd = open(R5_EFI_VARS_DEVICE, O_RDWR);
	if (fd < 0) {
		printf("open %s: %s\n", R5_EFI_VARS_DEVICE, strerror(errno));
		return 1;
	}

	struct {
		const char*	name;
		uint32		attributes;
		uint32		size;
		bool		otherVendor;
	} cases[] = {
		{ "PK", R5_EFI_BOOT_VARIABLE_ATTRIBUTES, 4, false },
		{ "SecureBoot", R5_EFI_BOOT_VARIABLE_ATTRIBUTES, 1, false },
		{ "Timeout", R5_EFI_BOOT_VARIABLE_ATTRIBUTES, 2, false },
		{ "BootOrder", R5_EFI_BOOT_VARIABLE_ATTRIBUTES, 0, false },
		{ "BootNext", R5_EFI_BOOT_VARIABLE_ATTRIBUTES, 3, false },
		{ "Boot00ff", R5_EFI_BOOT_VARIABLE_ATTRIBUTES, 16, false },
		{ "BootFFFF", R5_EFI_BOOT_VARIABLE_ATTRIBUTES | 0x20, 16, false },
		{ "db", R5_EFI_BOOT_VARIABLE_ATTRIBUTES, 4, true },
	};
	uint8 data[16] = {};
	int wrong = 0;
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		r5_efi_vars_request request;
		memset(&request, 0, sizeof(request));
		request.size = sizeof(request);
		strlcpy(request.name, cases[i].name, sizeof(request.name));
		request.vendor = kGlobalVariableGuid;
		if (cases[i].otherVendor) {
			// EFI_IMAGE_SECURITY_DATABASE_GUID
			efi_vendor_guid db = { 0xd719b2cb, 0x3d3a, 0x4596,
				{ 0xa3, 0xbc, 0xda, 0xd0, 0x0e, 0x67, 0x65, 0x6f } };
			request.vendor = db;
		}
		request.attributes = cases[i].attributes;
		request.data = data;
		request.data_size = cases[i].size;
		int result = ioctl(fd, R5_EFI_VARS_SET, &request, sizeof(request));
		status_t status = result == 0 ? B_OK : errno;
		bool ok = status == B_NOT_ALLOWED || status == B_BAD_VALUE;
		if (!ok)
			wrong++;
		printf("refused %s: %s (%s)\n", cases[i].name,
			ok ? "ok" : "NOT REFUSED", strerror(status));
	}
	close(fd);
	return wrong == 0 ? 0 : 1;
}


int
main(int argc, char** argv)
{
	if (argc >= 2 && strcmp(argv[1], "list") == 0)
		return list();
	if (argc >= 2 && strcmp(argv[1], "esp") == 0)
		return esp();
	if (argc >= 2 && strcmp(argv[1], "refused") == 0)
		return refused();
	if (argc >= 3 && strcmp(argv[1], "add") == 0) {
		uint16 number = 0;
		status_t status = r5_efi_add_boot_entry(argv[2],
			argc >= 4 ? argv[3] : NULL, &number);
		if (status != B_OK) {
			printf("add %s: %s\n", argv[2], strerror(status));
			return 1;
		}
		printf("number %04X\n", number);
		return 0;
	}
	if (argc >= 3 && strcmp(argv[1], "next") == 0) {
		status_t status = r5_efi_set_boot_next(
			(uint16)strtoul(argv[2], NULL, 16));
		printf("next %s: %s\n", argv[2], strerror(status));
		return status == B_OK ? 0 : 1;
	}
	fprintf(stderr, "usage: %s list | esp | add PARTITION [LOADER] | "
		"next XXXX | refused\n", argv[0]);
	return 2;
}
