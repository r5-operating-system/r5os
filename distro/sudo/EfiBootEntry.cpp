/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The firmware boot entry for the installer (docs/design/INSTALLER.md,
 * step 3; docs/LIBR5.md "Firmware boot entry"). See EfiBootEntry.h.
 *
 * The load option is the short form other systems write (efibootmgr's
 * default, Windows' own entry): a hard drive node with the partition's
 * number, start, size and signature, then the loader's file path. The
 * firmware finds the disk by the signature itself.
 *
 * Only Boot####, BootOrder and BootNext of the global GUID are written,
 * and /dev/misc/efi_vars refuses anything else. Every write is undone
 * when a later one fails, and BootOrder is read back.
 */


#include "EfiBootEntry.h"

#include <ByteOrder.h>
#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <DiskDeviceTypes.h>
#include <Partition.h>
#include <Path.h>

#include <r5_efi_vars.h>

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <syslog.h>
#include <unistd.h>


namespace {


static const char* const kDescription = "R5 Operating System";
static const uint32 kLoadOptionActive = 0x00000001;
static const size_t kHardDriveNodeSize = 42;
static const size_t kMaxLoaderPath = 255;
static const size_t kMaxDescription = 64;
static const size_t kMaxOption = 4096;
static const size_t kMaxOrderEntries = 2048;

static const efi_vendor_guid kGlobalVariableGuid = { 0x8be4df61, 0x93ca,
	0x11d2, { 0xaa, 0x0d, 0x00, 0xe0, 0x98, 0x03, 0x2b, 0x8c } };

// C12A7328-F81F-11D2-BA4B-00A0C93EC93B as stored in a GPT entry
static const uint8 kEspTypeGuid[16] = { 0x28, 0x73, 0x2a, 0xc1, 0x1f, 0xf8,
	0xd2, 0x11, 0xba, 0x4b, 0x00, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b };
static const uint8 kMbrEspType = 0xef;


static uint16
read16(const uint8* p)
{
	return (uint16)(p[0] | (p[1] << 8));
}


static uint32
read32(const uint8* p)
{
	return (uint32)p[0] | ((uint32)p[1] << 8) | ((uint32)p[2] << 16)
		| ((uint32)p[3] << 24);
}


static uint64
read64(const uint8* p)
{
	return (uint64)read32(p) | ((uint64)read32(p + 4) << 32);
}


static void
write16(uint8* p, uint16 value)
{
	p[0] = value & 0xff;
	p[1] = value >> 8;
}


static void
write32(uint8* p, uint32 value)
{
	for (int i = 0; i < 4; i++)
		p[i] = (value >> (8 * i)) & 0xff;
}


static void
write64(uint8* p, uint64 value)
{
	write32(p, (uint32)value);
	write32(p + 4, (uint32)(value >> 32));
}


/*!	A growing byte buffer; enough for a load option. */
struct Bytes {
	uint8	data[kMaxOption];
	size_t	size;

	Bytes() : size(0) {}

	bool Append(const void* bytes, size_t length)
	{
		if (size + length > sizeof(data))
			return false;
		memcpy(data + size, bytes, length);
		size += length;
		return true;
	}

	bool Equals(const Bytes& other) const
	{
		return size == other.size && memcmp(data, other.data, size) == 0;
	}
};


/*!	ASCII to UCS-2, terminated. */
static bool
append_ucs2(Bytes& bytes, const char* text)
{
	for (const char* c = text; ; c++) {
		uint8 unit[2] = { (uint8)*c, 0 };
		if (!bytes.Append(unit, 2))
			return false;
		if (*c == '\0')
			return true;
	}
}


//	#pragma mark - the variables


class Variables {
public:
	Variables()
	{
		fDevice = open(R5_EFI_VARS_DEVICE, O_RDWR | O_CLOEXEC);
		fStatus = fDevice >= 0 ? B_OK
			: (errno == ENOENT ? B_NOT_SUPPORTED : errno);
	}

	~Variables()
	{
		if (fDevice >= 0)
			close(fDevice);
	}

	status_t InitCheck() const { return fStatus; }

	// B_ENTRY_NOT_FOUND when the variable does not exist.
	status_t Get(const char* name, Bytes& value)
	{
		r5_efi_vars_request request;
		_Prepare(request, name);
		request.data = value.data;
		request.data_size = sizeof(value.data);
		if (ioctl(fDevice, R5_EFI_VARS_GET, &request, sizeof(request)) != 0)
			return errno;
		value.size = request.data_size;
		return B_OK;
	}

	// "value" NULL deletes.
	status_t Set(const char* name, const Bytes* value)
	{
		r5_efi_vars_request request;
		_Prepare(request, name);
		request.attributes = R5_EFI_BOOT_VARIABLE_ATTRIBUTES;
		if (value != NULL) {
			request.data = (void*)value->data;
			request.data_size = value->size;
		}
		if (ioctl(fDevice, R5_EFI_VARS_SET, &request, sizeof(request)) != 0)
			return errno;
		return B_OK;
	}

	// Steps through the names; "name" empty to start.
	status_t NextName(char* name, efi_vendor_guid& vendor)
	{
		r5_efi_vars_request request;
		_Prepare(request, name);
		request.vendor = vendor;
		if (ioctl(fDevice, R5_EFI_VARS_NEXT_NAME, &request,
				sizeof(request)) != 0) {
			return errno;
		}
		strlcpy(name, request.name, R5_EFI_VARS_NAME_SIZE);
		vendor = request.vendor;
		return B_OK;
	}

private:
	void _Prepare(r5_efi_vars_request& request, const char* name)
	{
		memset(&request, 0, sizeof(request));
		request.size = sizeof(request);
		strlcpy(request.name, name, sizeof(request.name));
		request.vendor = kGlobalVariableGuid;
	}

	int			fDevice;
	status_t	fStatus;
};


static bool
is_boot_option_name(const char* name, uint16* _number)
{
	if (strncmp(name, "Boot", 4) != 0 || strlen(name) != 8)
		return false;
	uint16 number = 0;
	for (int i = 4; i < 8; i++) {
		char c = name[i];
		number <<= 4;
		if (c >= '0' && c <= '9')
			number |= c - '0';
		else if (c >= 'A' && c <= 'F')
			number |= c - 'A' + 10;
		else
			return false;
	}
	*_number = number;
	return true;
}


static void
option_name(uint16 number, char* name)
{
	snprintf(name, R5_EFI_VARS_NAME_SIZE, "Boot%04X", number);
}


/*!	The device path list of a load option (EFI_LOAD_OPTION), or false when
	the bytes are not one.
*/
static bool
option_path_list(const Bytes& option, const uint8** _list, size_t* _size)
{
	if (option.size < 6)
		return false;
	size_t listSize = read16(option.data + 4);
	size_t offset = 6;
	// the description: UCS-2 up to and with its terminator
	while (true) {
		if (offset + 2 > option.size)
			return false;
		bool end = read16(option.data + offset) == 0;
		offset += 2;
		if (end)
			break;
	}
	if (offset + listSize > option.size)
		return false;
	*_list = option.data + offset;
	*_size = listSize;
	return true;
}


/*!	The bytes of the description of a load option, without its terminator:
	the UCS-2 text after the attributes and the path list size.
*/
static bool
option_description(const Bytes& option, const uint8** _text, size_t* _size)
{
	if (option.size < 6)
		return false;
	size_t offset = 6;
	while (true) {
		if (offset + 2 > option.size)
			return false;
		if (read16(option.data + offset) == 0)
			break;
		offset += 2;
	}
	*_text = option.data + 6;
	*_size = offset - 6;
	return true;
}


/*!	True when both options carry the same description. Only an entry R5
	made itself, with R5's own description, is taken over (installer
	security audit L4): an entry another program made for the same file
	stays as it is.
*/
static bool
same_description(const Bytes& a, const Bytes& b)
{
	const uint8* textA;
	const uint8* textB;
	size_t sizeA;
	size_t sizeB;
	return option_description(a, &textA, &sizeA)
		&& option_description(b, &textB, &sizeB)
		&& sizeA == sizeB && memcmp(textA, textB, sizeA) == 0;
}


//	#pragma mark - the partition


/*!	CRC-32 as GPT uses it (IEEE 802.3, reflected, as zlib's crc32()). */
static uint32
gpt_crc32(const uint8* data, size_t size)
{
	uint32 crc = 0xffffffff;
	for (size_t i = 0; i < size; i++) {
		crc ^= data[i];
		for (int bit = 0; bit < 8; bit++)
			crc = (crc >> 1) ^ (0xedb88320 & (0 - (crc & 1)));
	}
	return ~crc;
}


/*!	The partition table of the GPT header at block "headerBlock", only when
	the header and the table pass their CRCs and the header names that block
	as its own (installer security audit L4). The disk device manager uses
	the backup table when the primary one is broken, so the caller tries
	both. "entries" is malloc()ed.
*/
static status_t
read_gpt_table(int fd, uint32 blockSize, uint64 headerBlock,
	uint8** _entries, uint32* _count, uint32* _entrySize)
{
	*_entries = NULL;
	if (headerBlock > (uint64)INT64_MAX / blockSize)
		return B_BAD_DATA;
	uint8* block = (uint8*)malloc(blockSize);
	if (block == NULL)
		return B_NO_MEMORY;
	status_t status = B_OK;
	if (pread(fd, block, blockSize, (off_t)(headerBlock * blockSize))
			!= (ssize_t)blockSize) {
		status = B_IO_ERROR;
	} else if (memcmp(block, "EFI PART", 8) != 0)
		status = B_BAD_DATA;
	uint32 headerSize = status == B_OK ? read32(block + 12) : 0;
	if (status == B_OK && (headerSize < 92 || headerSize > blockSize))
		status = B_BAD_DATA;
	if (status == B_OK) {
		uint32 headerCRC = read32(block + 16);
		write32(block + 16, 0);
		if (gpt_crc32(block, headerSize) != headerCRC
			|| read64(block + 24) != headerBlock) {
			status = B_BAD_DATA;
		}
	}
	uint64 entriesBlock = 0;
	uint32 count = 0;
	uint32 entrySize = 0;
	uint32 entriesCRC = 0;
	if (status == B_OK) {
		entriesBlock = read64(block + 72);
		count = read32(block + 80);
		entrySize = read32(block + 84);
		entriesCRC = read32(block + 88);
		if (count == 0 || count > 1024 || entrySize < 128
			|| entrySize > 4096 || entrySize % 8 != 0
			|| entriesBlock > (uint64)INT64_MAX / blockSize) {
			status = B_BAD_DATA;
		}
	}
	free(block);
	if (status != B_OK)
		return status;

	size_t tableSize = (size_t)count * entrySize;
	uint8* entries = (uint8*)malloc(tableSize);
	if (entries == NULL)
		return B_NO_MEMORY;
	if (pread(fd, entries, tableSize, (off_t)(entriesBlock * blockSize))
			!= (ssize_t)tableSize) {
		free(entries);
		return B_IO_ERROR;
	}
	if (gpt_crc32(entries, tableSize) != entriesCRC) {
		free(entries);
		return B_BAD_DATA;
	}
	*_entries = entries;
	*_count = count;
	*_entrySize = entrySize;
	return B_OK;
}


/*!	True when the disk holds an ISO 9660 volume with an El Torito boot
	record: a hybrid ISO. Volume descriptors are 2048 bytes each from byte
	32768 on, until the terminator (type 255); the boot record is type 0
	with the identifier "CD001" and the system "EL TORITO SPECIFICATION"
	(edk2 ElTorito.c makes the same checks).
*/
static bool
has_el_torito(int fd)
{
	uint8 descriptor[2048];
	for (int32 i = 0; i < 32; i++) {
		off_t offset = 32768 + (off_t)i * sizeof(descriptor);
		if (pread(fd, descriptor, sizeof(descriptor), offset)
				!= (ssize_t)sizeof(descriptor)
			|| memcmp(descriptor + 1, "CD001", 5) != 0) {
			return false;
		}
		if (descriptor[0] == 255)
			return false;
		if (descriptor[0] == 0
			&& memcmp(descriptor + 7, "EL TORITO SPECIFICATION", 23) == 0) {
			return true;
		}
	}
	return false;
}


/*!	The hard drive device path node of the EFI system partition at
	"partitionPath", read from the disk's own partition table: GPT, or an
	plain MBR. A hybrid ISO (the anyboot stick) is refused with
	B_NOT_SUPPORTED: the firmware does not show its MBR partitions.
*/
static status_t
hard_drive_node(const char* partitionPath, uint8* node)
{
	BDiskDeviceRoster roster;
	BDiskDevice device;
	BPartition* partition;
	status_t status = roster.GetPartitionForPath(partitionPath, &device,
		&partition);
	if (status != B_OK)
		return status;
	if (partition == NULL || partition->IsDevice()
		|| partition->Parent() != &device) {
		// Only a partition of the disk itself, not one inside another.
		return B_BAD_VALUE;
	}

	uint32 blockSize = device.BlockSize();
	off_t offset = partition->Offset();
	off_t size = partition->Size();
	if (blockSize < 512 || blockSize > 65536 || offset % blockSize != 0
		|| size % blockSize != 0 || size == 0) {
		return B_BAD_VALUE;
	}
	uint64 startBlock = offset / blockSize;
	uint64 blockCount = size / blockSize;

	BPath devicePath;
	status = device.GetPath(&devicePath);
	if (status != B_OK)
		return status;
	const char* scheme = device.ContentType();
	if (scheme == NULL)
		return B_BAD_TYPE;

	int fd = open(devicePath.Path(), O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return errno;

	uint8* block = (uint8*)malloc(blockSize);
	if (block == NULL) {
		close(fd);
		return B_NO_MEMORY;
	}

	memset(node, 0, kHardDriveNodeSize);
	node[0] = 4;		// media device path
	node[1] = 1;		// hard drive
	write16(node + 2, kHardDriveNodeSize);
	write64(node + 8, startBlock);
	write64(node + 16, blockCount);

	status = B_ENTRY_NOT_FOUND;
	if (strcmp(scheme, kPartitionTypeEFI) == 0) {
		// The primary table, or the backup one at the disk's last block
		// when the primary fails its CRCs, as the disk device manager
		// chooses (installer security audit L4).
		uint8* entries = NULL;
		uint32 count = 0;
		uint32 entrySize = 0;
		status = read_gpt_table(fd, blockSize, 1, &entries, &count,
			&entrySize);
		off_t diskBlocks = device.Size() / blockSize;
		if (status != B_OK && diskBlocks > 2) {
			syslog(LOG_WARNING, "sudo_server: boot entry: the primary GPT of "
				"%s is not valid (%s), using the backup", devicePath.Path(),
				strerror(status));
			status = read_gpt_table(fd, blockSize, diskBlocks - 1, &entries,
				&count, &entrySize);
		}
		if (status == B_OK) {
			status = B_ENTRY_NOT_FOUND;
			for (uint32 i = 0; i < count; i++) {
				const uint8* entry = entries + (size_t)i * entrySize;
				uint64 first = read64(entry + 32);
				uint64 last = read64(entry + 40);
				if (first != startBlock || last < first
					|| last - first + 1 != blockCount) {
					continue;
				}
				if (memcmp(entry, kEspTypeGuid, 16) != 0) {
					status = B_BAD_TYPE;
					break;
				}
				write32(node + 4, i + 1);
				memcpy(node + 24, entry + 16, 16);
				node[40] = 2;	// GPT
				node[41] = 2;	// GUID signature
				status = B_OK;
				break;
			}
		}
		free(entries);
	} else if (strcmp(scheme, kPartitionTypeIntel) == 0) {
		if (has_el_torito(fd)) {
			// edk2's PartitionDxe (Partition.c, mPartitionDetectRoutineTable)
			// has three routines, GPT, UDF and MBR, and
			// PartitionDriverBindingStart() stops at the first that
			// succeeds. El Torito has no entry of its own:
			// PartitionInstallUdfChildHandles() (Udf.c) calls
			// PartitionInstallElToritoChildHandles() first and succeeds when
			// that made a child, so the MBR routine never runs. On a hybrid
			// ISO, such as R5's anyboot stick, the firmware only shows the
			// CD view, so an MBR hard drive node never matches and the
			// entry would not start (QEMU OVMF, 7 Dec 2026: "failed to
			// load ... Not Found").
			syslog(LOG_INFO, "sudo_server: boot entry: %s is on a hybrid "
				"ISO (El Torito); the firmware does not see its MBR "
				"partitions", partitionPath);
			status = B_NOT_SUPPORTED;
		} else if (pread(fd, block, blockSize, 0) != (ssize_t)blockSize)
			status = B_IO_ERROR;
		else if (block[510] != 0x55 || block[511] != 0xaa)
			status = B_BAD_DATA;
		else {
			// primary partitions only
			for (uint32 i = 0; i < 4; i++) {
				const uint8* entry = block + 446 + 16 * i;
				if (read32(entry + 8) != startBlock
					|| read32(entry + 12) != blockCount) {
					continue;
				}
				if (entry[4] != kMbrEspType) {
					status = B_BAD_TYPE;
					break;
				}
				write32(node + 4, i + 1);
				memcpy(node + 24, block + 440, 4);
				node[40] = 1;	// MBR
				node[41] = 1;	// 32-bit disk signature
				status = B_OK;
				break;
			}
		}
	} else
		status = B_BAD_TYPE;

	free(block);
	close(fd);
	return status;
}


/*!	"\EFI\BOOT\BOOTX64.EFI": printable ASCII, starting with a backslash,
	no "/" and no "..".
*/
static bool
valid_loader_path(const char* path)
{
	size_t length = strlen(path);
	if (length < 2 || length > kMaxLoaderPath || path[0] != '\\'
		|| strstr(path, "..") != NULL) {
		return false;
	}
	for (size_t i = 0; i < length; i++) {
		if (path[i] < 0x20 || path[i] > 0x7e || path[i] == '/')
			return false;
	}
	return true;
}


/*!	A firmware menu line: printable ASCII, 1 to 64 characters. */
static bool
valid_description(const char* description)
{
	size_t length = strlen(description);
	if (length == 0 || length > kMaxDescription)
		return false;
	for (size_t i = 0; i < length; i++) {
		if (description[i] < 0x20 || description[i] > 0x7e)
			return false;
	}
	return true;
}


static status_t
build_option(const uint8* hardDrive, const char* loaderPath,
	const char* description, Bytes& option)
{
	Bytes file;
	uint8 header[4] = { 4, 4, 0, 0 };	// media device path, file path
	size_t fileNodeSize = 4 + (strlen(loaderPath) + 1) * 2;
	write16(header + 2, fileNodeSize);
	if (!file.Append(header, 4) || !append_ucs2(file, loaderPath))
		return B_BAD_VALUE;

	static const uint8 kEnd[4] = { 0x7f, 0xff, 4, 0 };
	uint8 head[6];
	write32(head, kLoadOptionActive);
	write16(head + 4, kHardDriveNodeSize + file.size + sizeof(kEnd));
	if (!option.Append(head, sizeof(head))
		|| !append_ucs2(option, description)
		|| !option.Append(hardDrive, kHardDriveNodeSize)
		|| !option.Append(file.data, file.size)
		|| !option.Append(kEnd, sizeof(kEnd))) {
		return B_BAD_VALUE;
	}
	return B_OK;
}


/*!	False when the order does not fit: an entry is never dropped from the
	end without a word (installer security audit L4).
*/
static bool
order_bytes(const uint16* order, size_t count, Bytes& bytes)
{
	bytes.size = 0;
	for (size_t i = 0; i < count; i++) {
		uint8 entry[2];
		write16(entry, order[i]);
		if (!bytes.Append(entry, 2))
			return false;
	}
	return true;
}


}	// namespace


//	#pragma mark - public


/*!	efi_add_boot_entry() and, since 8 Dec 2026, efi_add_extra_boot_entry():
	"first" puts the entry first in BootOrder; otherwise an entry already in
	the order keeps its place and a new one goes to the end.
*/
static status_t
add_boot_entry(const char* partitionPath, const char* loaderPath,
	const char* description, bool first, uint16* _number)
{
	if (partitionPath == NULL || loaderPath == NULL || description == NULL
		|| _number == NULL
		|| strncmp(partitionPath, "/dev/disk/", 10) != 0
		|| !valid_loader_path(loaderPath)
		|| !valid_description(description)) {
		return B_BAD_VALUE;
	}

	uint8 hardDrive[kHardDriveNodeSize];
	status_t status = hard_drive_node(partitionPath, hardDrive);
	if (status != B_OK) {
		syslog(LOG_ERR, "sudo_server: boot entry: %s is not an EFI system "
			"partition R5 can name: %s", partitionPath, strerror(status));
		return status;
	}

	// About 36 KiB on the admin port thread's stack (256 KiB): six Bytes of
	// 4 KiB (these four, "value" in the walk and "check" below), "used"
	// (8 KiB) and "order" (4 KiB).
	Bytes option;
	Bytes existing;
	Bytes oldOrder;
	Bytes newOrder;
	uint8 used[65536 / 8];
	uint16 order[kMaxOrderEntries + 1];
	memset(used, 0, sizeof(used));

	Variables variables;
	if ((status = variables.InitCheck()) != B_OK)
		return status;

	status = build_option(hardDrive, loaderPath, description, option);
	if (status != B_OK)
		return status;
	const uint8* ourList;
	size_t ourListSize;
	option_path_list(option, &ourList, &ourListSize);

	// The current order. Missing is an empty list.
	status = variables.Get("BootOrder", oldOrder);
	if (status == B_ENTRY_NOT_FOUND)
		oldOrder.size = 0;
	else if (status != B_OK)
		return status;
	if (oldOrder.size % 2 != 0 || oldOrder.size / 2 > kMaxOrderEntries)
		return B_BAD_DATA;
	size_t orderCount = oldOrder.size / 2;
	for (size_t i = 0; i < orderCount; i++) {
		uint16 number = read16(oldOrder.data + 2 * i);
		used[number / 8] |= 1 << (number % 8);
	}

	// Every Boot####: mark the number as used, and look for an entry that
	// already starts this loader on this partition.
	bool found = false;
	uint16 number = 0;
	char name[R5_EFI_VARS_NAME_SIZE] = "";
	efi_vendor_guid vendor = {};
	while (true) {
		// Only the end of the list ends the walk. Any other error stops here
		// with nothing written: a number not seen yet could belong to an
		// entry outside BootOrder (a recovery or vendor entry).
		status = variables.NextName(name, vendor);
		if (status == B_ENTRY_NOT_FOUND)
			break;
		if (status != B_OK) {
			syslog(LOG_ERR, "sudo_server: boot entry: the variable list "
				"stopped after \"%s\": %s", name, strerror(status));
			return status;
		}
		uint16 candidate;
		if (memcmp(&vendor, &kGlobalVariableGuid, sizeof(vendor)) != 0
			|| !is_boot_option_name(name, &candidate)) {
			continue;
		}
		used[candidate / 8] |= 1 << (candidate % 8);
		if (found)
			continue;
		Bytes value;
		if (variables.Get(name, value) != B_OK)
			continue;
		const uint8* list;
		size_t listSize;
		if (option_path_list(value, &list, &listSize)
			&& listSize == ourListSize
			&& memcmp(list, ourList, listSize) == 0
			&& same_description(value, option)) {
			found = true;
			number = candidate;
			existing = value;
		}
	}

	char optionName[R5_EFI_VARS_NAME_SIZE];
	if (found)
		option_name(number, optionName);
	else {
		// The lowest number not seen, and one the firmware itself says does
		// not exist: an entry is never overwritten because the walk missed
		// it.
		uint32 unused = 0;
		while (true) {
			while (unused <= 0xffff
				&& (used[unused / 8] & (1 << (unused % 8))) != 0) {
				unused++;
			}
			if (unused > 0xffff)
				return B_DEVICE_FULL;
			option_name((uint16)unused, optionName);
			status = variables.Get(optionName, existing);
			if (status == B_ENTRY_NOT_FOUND)
				break;
			if (status != B_OK && status != B_BUFFER_OVERFLOW)
				return status;
			// It exists after all.
			used[unused / 8] |= 1 << (unused % 8);
		}
		number = (uint16)unused;
		existing.size = 0;
	}
	bool wroteOption = false;
	if (!found || !existing.Equals(option)) {
		status = variables.Set(optionName, &option);
		if (status != B_OK) {
			syslog(LOG_ERR, "sudo_server: boot entry: writing %s failed: %s",
				optionName, strerror(status));
			return status;
		}
		wroteOption = true;
	}

	// The new order: ours first, then every other entry as it was. An
	// extra entry keeps its place, or goes to the end.
	size_t count = 0;
	if (first)
		order[count++] = number;
	bool listed = false;
	for (size_t i = 0; i < orderCount; i++) {
		uint16 entry = read16(oldOrder.data + 2 * i);
		if (entry == number) {
			listed = true;
			if (first)
				continue;
		}
		if (count <= kMaxOrderEntries)
			order[count++] = entry;
	}
	if (!first && !listed && count <= kMaxOrderEntries)
		order[count++] = number;
	if (!order_bytes(order, count, newOrder)) {
		// 2048 entries and R5's do not fit in the variable: nothing is
		// dropped, the entry is put back.
		syslog(LOG_ERR, "sudo_server: boot entry: BootOrder has no room; "
			"putting the entry back");
		if (wroteOption)
			variables.Set(optionName, found ? &existing : NULL);
		return B_DEVICE_FULL;
	}

	if (!newOrder.Equals(oldOrder)) {
		status = variables.Set("BootOrder", &newOrder);
		Bytes check;
		if (status == B_OK) {
			status = variables.Get("BootOrder", check);
			if (status == B_OK && !check.Equals(newOrder))
				status = B_ERROR;
		}
		if (status != B_OK) {
			syslog(LOG_ERR, "sudo_server: boot entry: BootOrder not written "
				"(%s); putting the variables back", strerror(status));
			// The order first, then the entry. An order that did not exist
			// before cannot be deleted (/dev/misc/efi_vars refuses it); it
			// then only lists entries that exist.
			if (oldOrder.size > 0)
				variables.Set("BootOrder", &oldOrder);
			if (wroteOption)
				variables.Set(optionName, found ? &existing : NULL);
			return status;
		}
	}

	syslog(LOG_INFO, "sudo_server: boot entry %s \"%s\" for %s %s, %s of "
		"%zu in BootOrder", optionName, description, partitionPath,
		found ? (wroteOption ? "updated" : "already there") : "added",
		first ? "first" : "kept or last", count);
	*_number = number;
	return B_OK;
}


status_t
efi_add_boot_entry(const char* partitionPath, const char* loaderPath,
	uint16* _number)
{
	return add_boot_entry(partitionPath, loaderPath, kDescription, true,
		_number);
}


status_t
efi_add_extra_boot_entry(const char* partitionPath, const char* loaderPath,
	const char* description, uint16* _number)
{
	return add_boot_entry(partitionPath, loaderPath, description, false,
		_number);
}


status_t
efi_set_boot_next(uint16 number)
{
	Variables variables;
	status_t status = variables.InitCheck();
	if (status != B_OK)
		return status;

	char optionName[R5_EFI_VARS_NAME_SIZE];
	option_name(number, optionName);
	// The entry must exist. One with more optional data than fits here
	// (B_BUFFER_OVERFLOW) exists too.
	Bytes option;
	status = variables.Get(optionName, option);
	if (status != B_OK && status != B_BUFFER_OVERFLOW)
		return status;

	Bytes value;
	write16(value.data, number);
	value.size = 2;
	status = variables.Set("BootNext", &value);
	Bytes check;
	if (status == B_OK) {
		status = variables.Get("BootNext", check);
		if (status == B_OK && !check.Equals(value))
			status = B_ERROR;
		if (status != B_OK) {
			// A BootNext that is not what was asked for is worse than none.
			variables.Set("BootNext", NULL);
		}
	}
	if (status != B_OK) {
		syslog(LOG_ERR, "sudo_server: BootNext %s not set: %s", optionName,
			strerror(status));
		return status;
	}
	syslog(LOG_INFO, "sudo_server: BootNext is %s", optionName);
	return B_OK;
}
