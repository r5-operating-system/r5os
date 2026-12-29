/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	r5-start: steps 7 and 8 of R5 Setup for Windows (docs/design/
	WINDOWS-SETUP.md, sections 5 and 6). R5's EFI loader goes to
	EFI\R5\R5X64.EFI on the EFI system partition of Windows' disk, and the
	firmware gets the start entry "R5 Operating System", first in BootOrder
	with Windows Boot Manager after it, and BootNext. Nothing in EFI\BOOT or
	EFI\Microsoft is touched; only Boot####, BootOrder and BootNext are
	written. The bytes are the installer's (distro/installcore/R5EfiBoot.h).

	r5-start loader <R5 image> <drive letter> <journal>
	r5-start entry <drive letter> <journal> [--variables <folder>]
	r5-start undo <journal> [--variables <folder>]
	r5-start remove <drive letter> [--variables <folder>]
	r5-start entered <drive letter> [--variables <folder>]
	r5-start firmware

	The loader is the one of the image's EFI partition (EFI\BOOT\
	BOOTX64.EFI in the anyboot image's FAT partition, MBR type 0xef), the
	same haiku_loader.efi the installer copies from the system package.
	"entered" says whether the firmware can start R5: exit 0 when BootOrder
	lists R5's entry, 1 when it doesn't, 2 when that can't be read. An install
	that stopped after that point is a finished one.
	--variables keeps the firmware's variables as files in a folder (a
	test, as the design's test plan asks); "firmware" only reads BootOrder,
	to show that the firmware answers.
*/


#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

#include <windows.h>
#include <io.h>
#include <winioctl.h>

#include "R5EfiBoot.h"
#include "Firmware.h"
#include "RoomSpace.h"
#include "StorageSession.h"


// File-local, also the types: R5Setup.exe links every tool into one program
// (app/Tools.cpp), where two tools' types of the same name must not meet.
namespace {


static const wchar_t* kGlobalGuid = R5_EFI_GLOBAL_GUID_W;
// R5_VENDOR_GUID_INIT of distro/kernel/headers/private/drivers/
// r5_boot_try.h, under which the boot loader reads R5BootMenu
// (r5_boot_menu.h).
static const wchar_t* kR5VendorGuid = L"{83004FC5-24E6-4807-A24B-1F64EA99FEE0}";
static const char* kBootMenuName = "R5BootMenu";
// R5_BOOT_TRY_NAME: how often the boot loader tries a new build.
static const char* kBootTryName = "R5BootTry";
// The numbers searched for R5's entries besides those in BootOrder:
// r5-start and the installer take the lowest free number.
static const uint32_t kOptionSearchEnd = 0x100;
static const size_t kMaxVariable = 65536;
static const DWORD kBootVariableAttributes = 0x7;
	// non-volatile, boot service, runtime


// #pragma mark - the journal


struct Journal {
	Journal()
		:
		loaderWritten(false),
		folderMade(false),
		oldLoaderKept(false),
		entryWritten(false),
		entryNumber(0),
		entryMade(false),
		orderExisted(false),
		bootNextExisted(false)
	{
	}

	std::string	espVolume;
	bool		loaderWritten;
	bool		folderMade;
	bool		oldLoaderKept;
	bool		entryWritten;
	uint16_t	entryNumber;
	bool		entryMade;
	R5Bytes		newEntry;
		// What R5 Setup writes, and the hard drive node in it: the firmware
		// may keep the entry in a longer form.
	R5Bytes		newNode;
	R5Bytes		oldEntry;
	bool		orderExisted;
	R5Bytes		oldOrder;
	R5Bytes		newOrder;
	bool		bootNextExisted;
	R5Bytes		oldBootNext;
};


static std::string
to_hex(const R5Bytes& bytes)
{
	static const char kDigits[] = "0123456789abcdef";
	std::string text;
	for (size_t i = 0; i < bytes.size(); i++) {
		text += kDigits[bytes[i] >> 4];
		text += kDigits[bytes[i] & 0xf];
	}
	return text;
}


static R5Bytes
from_hex(const std::string& text)
{
	R5Bytes bytes;
	for (size_t i = 0; i + 1 < text.size(); i += 2)
		bytes.push_back((uint8_t)strtoul(text.substr(i, 2).c_str(), NULL, 16));
	return bytes;
}


static bool
write_journal(const char* path, const Journal& journal)
{
	std::string temporary = std::string(path) + ".new";
	FILE* file = fopen(temporary.c_str(), "w");
	if (file == NULL)
		return false;
	fprintf(file, "esp_volume=%s\nloader_written=%d\nfolder_made=%d\n"
		"old_loader_kept=%d\nentry_written=%d\nentry_number=%u\n"
		"entry_made=%d\nnew_entry=%s\nnew_node=%s\nold_entry=%s\n"
		"order_existed=%d\nold_order=%s\n"
		"new_order=%s\nboot_next_existed=%d\nold_boot_next=%s\n",
		journal.espVolume.c_str(), journal.loaderWritten, journal.folderMade,
		journal.oldLoaderKept, journal.entryWritten, journal.entryNumber,
		journal.entryMade, to_hex(journal.newEntry).c_str(),
		to_hex(journal.newNode).c_str(), to_hex(journal.oldEntry).c_str(),
		journal.orderExisted, to_hex(journal.oldOrder).c_str(),
		to_hex(journal.newOrder).c_str(), journal.bootNextExisted,
		to_hex(journal.oldBootNext).c_str());
	bool ok = fflush(file) == 0 && ferror(file) == 0
		&& FlushFileBuffers((HANDLE)_get_osfhandle(_fileno(file)));
	ok = fclose(file) == 0 && ok;
	return ok && r5_replace_file(temporary, path);
}


/*!	One line without its end, of any length: a start entry's bytes are in
	the journal as one. */
static bool
read_line(FILE* file, std::string& line)
{
	line.clear();
	char part[4096];
	while (fgets(part, sizeof(part), file) != NULL) {
		line += part;
		if (line[line.size() - 1] == '\n') {
			line.erase(line.find_last_not_of("\r\n") + 1);
			return true;
		}
	}
	return !line.empty();
}


static bool
read_journal(const char* path, Journal& journal)
{
	FILE* file = fopen(path, "r");
	if (file == NULL)
		return false;
	std::string line;
	while (read_line(file, line)) {
		size_t equals = line.find('=');
		if (equals == std::string::npos)
			continue;
		std::string key = line.substr(0, equals);
		const char* value = line.c_str() + equals + 1;
		if (key == "esp_volume")
			journal.espVolume = value;
		else if (key == "loader_written")
			journal.loaderWritten = atoi(value) != 0;
		else if (key == "folder_made")
			journal.folderMade = atoi(value) != 0;
		else if (key == "old_loader_kept")
			journal.oldLoaderKept = atoi(value) != 0;
		else if (key == "entry_written")
			journal.entryWritten = atoi(value) != 0;
		else if (key == "entry_number")
			journal.entryNumber = (uint16_t)atoi(value);
		else if (key == "entry_made")
			journal.entryMade = atoi(value) != 0;
		else if (key == "new_entry")
			journal.newEntry = from_hex(value);
		else if (key == "new_node")
			journal.newNode = from_hex(value);
		else if (key == "old_entry")
			journal.oldEntry = from_hex(value);
		else if (key == "order_existed")
			journal.orderExisted = atoi(value) != 0;
		else if (key == "old_order")
			journal.oldOrder = from_hex(value);
		else if (key == "new_order")
			journal.newOrder = from_hex(value);
		else if (key == "boot_next_existed")
			journal.bootNextExisted = atoi(value) != 0;
		else if (key == "old_boot_next")
			journal.oldBootNext = from_hex(value);
	}
	bool ok = !ferror(file);
	fclose(file);
	return ok;
}


// #pragma mark - the firmware's variables


/*!	Boot####, BootOrder and BootNext of the global GUID: in the firmware,
	or with a folder as files of that name (a test).
*/
class Variables {
public:
	Variables(const char* folder)
		:
		fFolder(folder != NULL ? folder : "")
	{
	}

	bool InFirmware() const { return fFolder.empty(); }

	//! 0, 1 when it does not exist, -1 on an error. \a guid NULL is
	//! EFI_GLOBAL_VARIABLE.
	int Get(const std::string& name, R5Bytes& value, DWORD* _error = NULL,
		const wchar_t* guid = NULL)
	{
		value.clear();
		if (!InFirmware()) {
			FILE* file = fopen((fFolder + "\\" + name).c_str(), "rb");
			if (file == NULL)
				return 1;
			uint8_t buffer[R5_EFI_MAX_OPTION];
			size_t size;
			while ((size = fread(buffer, 1, sizeof(buffer), file)) > 0)
				value.insert(value.end(), buffer, buffer + size);
			bool ok = !ferror(file);
			fclose(file);
			return ok ? 0 : -1;
		}
		std::wstring wideName(name.begin(), name.end());
		R5Bytes buffer(R5_EFI_MAX_OPTION);
		while (true) {
			DWORD size = GetFirmwareEnvironmentVariableExW(wideName.c_str(),
				guid != NULL ? guid : kGlobalGuid, &buffer[0],
				(DWORD)buffer.size(), NULL);
			if (size != 0) {
				value.assign(buffer.begin(), buffer.begin() + size);
				return 0;
			}
			DWORD error = GetLastError();
			if (error == ERROR_INSUFFICIENT_BUFFER
				&& buffer.size() < kMaxVariable) {
				// Another system's entry can be longer than R5's.
				buffer.resize(buffer.size() * 2);
				continue;
			}
			if (_error != NULL)
				*_error = error;
			return error == ERROR_ENVVAR_NOT_FOUND ? 1 : -1;
		}
	}

	//! \a value NULL deletes.
	bool Set(const std::string& name, const R5Bytes* value,
		const wchar_t* guid = NULL)
	{
		if (!InFirmware()) {
			std::string path = fFolder + "\\" + name;
			if (value == NULL)
				return DeleteFileA(path.c_str())
					|| GetLastError() == ERROR_FILE_NOT_FOUND;
			FILE* file = fopen(path.c_str(), "wb");
			if (file == NULL)
				return false;
			bool ok = value->empty()
				|| fwrite(&(*value)[0], 1, value->size(), file)
					== value->size();
			return fclose(file) == 0 && ok;
		}
		std::wstring wideName(name.begin(), name.end());
		return SetFirmwareEnvironmentVariableExW(wideName.c_str(),
			guid != NULL ? guid : kGlobalGuid, value != NULL && !value->empty()
				? (void*)&(*value)[0] : NULL,
			value != NULL ? (DWORD)value->size() : 0,
			kBootVariableAttributes) != 0
			// Deleted already, by an undo before this one.
			|| (value == NULL && GetLastError() == ERROR_ENVVAR_NOT_FOUND);
	}

private:
	std::string	fFolder;
};


// #pragma mark - the loader from the image


/*!	A file of a FAT volume (12, 16 or 32) inside \a file from \a start, by
	its short names ("EFI", "BOOT", "BOOTX64.EFI").
*/
class FatReader {
public:
	FatReader(FILE* file, int64_t start)
		:
		fFile(file),
		fStart(start),
		fOK(false)
	{
		uint8_t boot[512];
		if (!_Read(0, boot, sizeof(boot)) || boot[510] != 0x55
			|| boot[511] != 0xaa) {
			return;
		}
		fBytesPerSector = boot[11] | (boot[12] << 8);
		fSectorsPerCluster = boot[13];
		uint32_t reserved = boot[14] | (boot[15] << 8);
		uint32_t fats = boot[16];
		fRootEntries = boot[17] | (boot[18] << 8);
		uint32_t totalSectors = boot[19] | (boot[20] << 8);
		uint32_t fatSize = boot[22] | (boot[23] << 8);
		if (totalSectors == 0)
			totalSectors = read32(boot + 32);
		if (fatSize == 0)
			fatSize = read32(boot + 36);
		fRootCluster = read32(boot + 44);
		if (fBytesPerSector < 512 || fSectorsPerCluster == 0 || fats == 0)
			return;

		fFatStart = reserved;
		fRootStart = reserved + fats * fatSize;
		uint32_t rootSectors = (fRootEntries * 32 + fBytesPerSector - 1)
			/ fBytesPerSector;
		fDataStart = fRootStart + rootSectors;
		uint32_t clusters = (totalSectors - fDataStart) / fSectorsPerCluster;
		fType = clusters < 4085 ? 12 : clusters < 65525 ? 16 : 32;
		fOK = true;
	}

	bool ReadFile(const char* const* names, R5Bytes& data)
	{
		if (!fOK)
			return false;
		// The root directory: a fixed region on FAT12/16, a cluster chain
		// on FAT32.
		R5Bytes directory;
		if (fType == 32) {
			if (!_ReadChain(fRootCluster, (uint32_t)-1, directory))
				return false;
		} else {
			directory.resize((size_t)fRootEntries * 32);
			if (!_Read((int64_t)fRootStart * fBytesPerSector, &directory[0],
					directory.size())) {
				return false;
			}
		}

		for (int i = 0; names[i] != NULL; i++) {
			uint32_t cluster;
			uint32_t size;
			bool isDirectory;
			if (!_Find(directory, names[i], cluster, size, isDirectory))
				return false;
			bool last = names[i + 1] == NULL;
			if (last != !isDirectory)
				return false;
			R5Bytes next;
			if (!_ReadChain(cluster, last ? size : (uint32_t)-1, next))
				return false;
			if (last) {
				data = next;
				return true;
			}
			directory = next;
		}
		return false;
	}

private:
	static uint32_t read32(const uint8_t* p)
	{
		return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
			| ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
	}

	bool _Read(int64_t offset, void* buffer, size_t size)
	{
		return _fseeki64(fFile, fStart + offset, SEEK_SET) == 0
			&& fread(buffer, 1, size, fFile) == size;
	}

	bool _Next(uint32_t cluster, uint32_t& next)
	{
		uint8_t bytes[4] = { 0, 0, 0, 0 };
		int64_t fat = (int64_t)fFatStart * fBytesPerSector;
		if (fType == 12) {
			if (!_Read(fat + cluster + cluster / 2, bytes, 2))
				return false;
			uint32_t value = bytes[0] | (bytes[1] << 8);
			next = cluster & 1 ? value >> 4 : value & 0xfff;
			if (next >= 0xff8)
				next = 0x0ffffff8;
		} else if (fType == 16) {
			if (!_Read(fat + cluster * 2, bytes, 2))
				return false;
			next = bytes[0] | (bytes[1] << 8);
			if (next >= 0xfff8)
				next = 0x0ffffff8;
		} else {
			if (!_Read(fat + cluster * 4, bytes, 4))
				return false;
			next = read32(bytes) & 0x0fffffff;
		}
		return true;
	}

	bool _ReadChain(uint32_t cluster, uint32_t size, R5Bytes& data)
	{
		data.clear();
		size_t clusterBytes = (size_t)fSectorsPerCluster * fBytesPerSector;
		for (int guard = 0; cluster >= 2 && cluster < 0x0ffffff8; guard++) {
			if (guard > 1 << 20)
				return false;
			size_t at = data.size();
			data.resize(at + clusterBytes);
			int64_t offset = ((int64_t)fDataStart
				+ (int64_t)(cluster - 2) * fSectorsPerCluster)
				* fBytesPerSector;
			if (!_Read(offset, &data[at], clusterBytes)
				|| !_Next(cluster, cluster)) {
				return false;
			}
			if (size != (uint32_t)-1 && data.size() >= size)
				break;
		}
		if (size != (uint32_t)-1) {
			if (data.size() < size)
				return false;
			data.resize(size);
		}
		return true;
	}

	bool _Find(const R5Bytes& directory, const char* name, uint32_t& cluster,
		uint32_t& size, bool& isDirectory)
	{
		// The 8.3 form: "BOOTX64.EFI" is "BOOTX64 EFI".
		char shortName[11];
		memset(shortName, ' ', sizeof(shortName));
		const char* dot = strchr(name, '.');
		size_t baseLength = dot != NULL ? (size_t)(dot - name) : strlen(name);
		if (baseLength > 8 || (dot != NULL && strlen(dot + 1) > 3))
			return false;
		memcpy(shortName, name, baseLength);
		if (dot != NULL)
			memcpy(shortName + 8, dot + 1, strlen(dot + 1));

		for (size_t i = 0; i + 32 <= directory.size(); i += 32) {
			const uint8_t* entry = &directory[i];
			if (entry[0] == 0)
				break;
			if (entry[0] == 0xe5 || entry[11] == 0x0f || (entry[11] & 0x08))
				continue;
			if (memcmp(entry, shortName, 11) != 0)
				continue;
			cluster = (entry[26] | (entry[27] << 8))
				| ((uint32_t)(entry[20] | (entry[21] << 8)) << 16);
			size = read32(entry + 28);
			isDirectory = (entry[11] & 0x10) != 0;
			return true;
		}
		return false;
	}

	FILE*		fFile;
	int64_t		fStart;
	bool		fOK;
	uint32_t	fBytesPerSector;
	uint32_t	fSectorsPerCluster;
	uint32_t	fRootEntries;
	uint32_t	fRootCluster;
	uint32_t	fFatStart;
	uint32_t	fRootStart;
	uint32_t	fDataStart;
	int			fType;
};


static bool
read_image_loader(const char* imagePath, R5Bytes& loader)
{
	FILE* file = fopen(imagePath, "rb");
	if (file == NULL) {
		fprintf(stderr, "cannot open %s\n", imagePath);
		return false;
	}
	uint8_t mbr[512];
	bool ok = fread(mbr, 1, sizeof(mbr), file) == sizeof(mbr)
		&& mbr[510] == 0x55 && mbr[511] == 0xaa;
	int64_t start = -1;
	for (int i = 0; ok && i < 4; i++) {
		const uint8_t* entry = mbr + 446 + 16 * i;
		if (entry[4] == 0xef) {
			start = (int64_t)(entry[8] | (entry[9] << 8) | (entry[10] << 16)
				| ((uint32_t)entry[11] << 24)) * 512;
			printf("EFI partition in the MBR: entry %d, byte %lld\n", i,
				(long long)start);
			break;
		}
	}
	if (start < 0) {
		fprintf(stderr, "the image has no EFI partition\n");
		fclose(file);
		return false;
	}

	static const char* const kPath[] = { "EFI", "BOOT", "BOOTX64.EFI", NULL };
	FatReader fat(file, start);
	ok = fat.ReadFile(kPath, loader);
	fclose(file);
	if (!ok || loader.size() < 2 || loader[0] != 'M' || loader[1] != 'Z') {
		fprintf(stderr, "the image's EFI\\BOOT\\BOOTX64.EFI was not found\n");
		return false;
	}
	printf("Loader: %zu bytes\n", loader.size());
	return true;
}


// #pragma mark - Windows' disk


struct Esp {
	DiskInfo		disk;
	PartitionInfo	partition;
	std::string		volume;		// "\\?\Volume{...}\"
};


static int
find_esp(StorageSession& storage, char letter, Esp& esp)
{
	std::string error;
	if (r5_find_esp(storage, letter, esp.disk, esp.partition, esp.volume,
			error) != 0) {
		fprintf(stderr, "%s\n", error.c_str());
		return 1;
	}
	printf("EFI system partition: disk %u, partition %u at %llu, %s\n",
		esp.disk.number, esp.partition.partitionNumber,
		(unsigned long long)esp.partition.offset, esp.volume.c_str());
	return 0;
}


static bool
read_disk(HANDLE disk, uint64_t offset, void* buffer, DWORD size)
{
	LARGE_INTEGER position;
	position.QuadPart = (LONGLONG)offset;
	DWORD done = 0;
	return SetFilePointerEx(disk, position, NULL, FILE_BEGIN)
		&& ReadFile(disk, buffer, size, &done, NULL) && done == size;
}


/*!	The hard drive node of the EFI system partition, from the disk's own
	GPT: the primary table, or the backup one when the primary fails its
	CRCs (as sudo_server).
*/
static int
hard_drive_node(const Esp& esp, uint8_t node[R5_EFI_HARD_DRIVE_NODE_SIZE])
{
	char path[64];
	snprintf(path, sizeof(path), "\\\\.\\PhysicalDrive%u", esp.disk.number);
	HANDLE disk = CreateFileA(path, GENERIC_READ,
		FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	if (disk == INVALID_HANDLE_VALUE) {
		fprintf(stderr, "cannot read %s\n", path);
		return 1;
	}
	uint32_t blockSize = esp.disk.logicalSectorSize;
	uint64_t diskBlocks = blockSize != 0 ? esp.disk.size / blockSize : 0;
	int result = 1;
	if (blockSize >= 512 && blockSize <= 65536
		&& esp.partition.offset % blockSize == 0
		&& esp.partition.size % blockSize == 0) {
		uint64_t headers[2] = { 1, diskBlocks - 1 };
		R5Bytes block(blockSize);
		for (int i = 0; i < 2 && result != 0; i++) {
			uint64_t entriesBlock;
			uint32_t count;
			uint32_t entrySize;
			if (!read_disk(disk, headers[i] * blockSize, &block[0], blockSize)
				|| r5_gpt_check_header(&block[0], blockSize, headers[i],
					entriesBlock, count, entrySize) != 0) {
				continue;
			}
			uint32_t entriesCRC = block[88] | (block[89] << 8)
				| (block[90] << 16) | ((uint32_t)block[91] << 24);
			size_t tableSize = (size_t)count * entrySize;
			size_t readSize = (tableSize + blockSize - 1) / blockSize
				* blockSize;
			R5Bytes table(readSize);
			if (!read_disk(disk, entriesBlock * blockSize, &table[0],
					(DWORD)readSize)) {
				continue;
			}
			int status = r5_efi_gpt_hard_drive_node(&table[0], count,
				entrySize, entriesCRC, esp.partition.offset / blockSize,
				esp.partition.size / blockSize, node);
			if (status == -2) {
				fprintf(stderr, "the partition is not an EFI system "
					"partition\n");
				break;
			}
			if (status == 0) {
				printf("GPT %s table: entry %u\n", i == 0 ? "primary"
					: "backup", node[4] | (node[5] << 8));
				result = 0;
			}
		}
	}
	CloseHandle(disk);
	if (result != 0)
		fprintf(stderr, "the EFI system partition is not in a valid GPT\n");
	return result;
}


// #pragma mark - the commands


static bool
read_whole_file(const std::string& path, R5Bytes& data)
{
	FILE* file = fopen(path.c_str(), "rb");
	if (file == NULL)
		return false;
	data.clear();
	uint8_t buffer[65536];
	size_t size;
	while ((size = fread(buffer, 1, sizeof(buffer), file)) > 0)
		data.insert(data.end(), buffer, buffer + size);
	bool ok = !ferror(file);
	fclose(file);
	return ok;
}


static bool
exists(const std::string& path)
{
	return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}


/*!	EFI\R5 as the journal says it was: the loader kept from before in its
	place again, or none. A stop before the old loader was put aside leaves
	that one where it is. True when there is nothing left to do.
*/
static bool
take_loader_back(const Journal& journal)
{
	std::string folder = journal.espVolume + "EFI\\" R5_EFI_LOADER_FOLDER;
	std::string target = folder + "\\" R5_EFI_LOADER_NAME_X64;
	std::string previous = folder + "\\R5X64_r5prev.EFI";
	if (!exists(journal.espVolume + "EFI") && !exists(journal.espVolume)) {
		fprintf(stderr, "the EFI system partition was not found\n");
		return false;
	}
	DeleteFileA((target + ".r5-setup").c_str());
	bool ok = true;
	if (journal.oldLoaderKept) {
		if (exists(previous))
			ok = r5_replace_file(previous, target);
	} else if (exists(target))
		ok = DeleteFileA(target.c_str()) != 0;
	// A folder with someone else's file in it stays.
	if (journal.folderMade && exists(folder)
		&& !RemoveDirectoryA(folder.c_str())
		&& GetLastError() != ERROR_DIR_NOT_EMPTY) {
		ok = false;
	}
	return ok;
}


/*!	Step 7: R5's loader into EFI\R5, written under a temporary name and
	renamed when complete. A loader already there is kept as
	R5X64_r5prev.EFI until the undo or the next install.
*/
static int
write_loader(StorageSession& storage, const char* image, char letter,
	const char* journalPath)
{
	R5Bytes loader;
	if (!read_image_loader(image, loader))
		return 1;
	Esp esp;
	if (find_esp(storage, letter, esp) != 0)
		return 1;

	// Another system's start files next to Windows' (Linux, another
	// loader): R5 does not install there (the installer's rule).
	std::string efi = esp.volume + "EFI";
	std::string other;
	if (r5_esp_has_other_system(esp.volume, other)) {
		fprintf(stderr, "the EFI system partition holds the start files of a "
			"system other than Windows (EFI\\%s)\n", other.c_str());
		return 1;
	}

	Journal journal;
	journal.espVolume = esp.volume;
	std::string folder = efi + "\\" R5_EFI_LOADER_FOLDER;
	std::string target = folder + "\\" R5_EFI_LOADER_NAME_X64;
	std::string temporary = target + ".r5-setup";
	std::string previous = folder + "\\R5X64_r5prev.EFI";
	journal.folderMade = !exists(folder);
	journal.oldLoaderKept = exists(target);
	journal.loaderWritten = true;
	// One kept by an earlier install: the undo would take it for this one's.
	if (journal.oldLoaderKept && exists(previous)
		&& !DeleteFileA(previous.c_str())) {
		fprintf(stderr, "%s cannot be removed (%lu)\n", previous.c_str(),
			GetLastError());
		return 1;
	}
	if (!write_journal(journalPath, journal)) {
		fprintf(stderr, "cannot write the journal\n");
		return 1;
	}

	bool ok = (exists(efi) || CreateDirectoryA(efi.c_str(), NULL))
		&& (!journal.folderMade || CreateDirectoryA(folder.c_str(), NULL));
	if (ok) {
		FILE* file = fopen(temporary.c_str(), "wb");
		ok = file != NULL
			&& fwrite(&loader[0], 1, loader.size(), file) == loader.size();
		if (file != NULL) {
			// On the disk before it gets the loader's name: a power cut may
			// not leave that name on an empty file.
			ok = ok && fflush(file) == 0
				&& FlushFileBuffers((HANDLE)_get_osfhandle(_fileno(file)));
			ok = fclose(file) == 0 && ok;
		}
	}
	if (ok && journal.oldLoaderKept) {
		ok = MoveFileExA(target.c_str(), previous.c_str(),
			MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
	}
	if (ok) {
		ok = MoveFileExA(temporary.c_str(), target.c_str(),
			MOVEFILE_WRITE_THROUGH) != 0;
	}
	R5Bytes check;
	if (ok)
		ok = read_whole_file(target, check) && check == loader;
	if (!ok) {
		fprintf(stderr, "writing the loader failed (%lu); undoing\n",
			GetLastError());
		// The journal stays when this did not work, for the undo.
		if (take_loader_back(journal))
			DeleteFileA(journalPath);
		return 1;
	}
	printf("Wrote %s (%zu bytes, read back the same)\n", target.c_str(),
		check.size());
	return 0;
}


/*!	Whether the start entry \a value is R5's: R5's description, and R5's
	loader on the partition of \a node. \a option is the one R5 writes.
*/
static bool
is_r5_entry(const R5Bytes& value, const R5Bytes& option,
	const uint8_t node[R5_EFI_HARD_DRIVE_NODE_SIZE])
{
	return r5_efi_same_description(value, option)
		&& r5_efi_option_starts(value, node, R5_EFI_LOADER_PATH_X64);
}


/*!	Step 8: the start entry, first in BootOrder, and BootNext. Every
	write is read back; a failed one puts the variables back.
*/
static int
write_entry(StorageSession& storage, char letter, const char* journalPath,
	Variables& variables)
{
	Journal journal;
	if (!read_journal(journalPath, journal) || !journal.loaderWritten) {
		fprintf(stderr, "the loader is not written yet (no journal)\n");
		return 1;
	}
	if (variables.InFirmware() && !r5_firmware_enable_privilege()) {
		fprintf(stderr, "the firmware's variables cannot be written by this "
			"program (no privilege)\n");
		return 1;
	}
	Esp esp;
	if (find_esp(storage, letter, esp) != 0)
		return 1;
	uint8_t node[R5_EFI_HARD_DRIVE_NODE_SIZE];
	if (hard_drive_node(esp, node) != 0)
		return 1;
	R5Bytes option;
	if (!r5_efi_build_load_option(node, R5_EFI_LOADER_PATH_X64,
			R5_EFI_DESCRIPTION, option)) {
		fprintf(stderr, "the start entry cannot be made\n");
		return 1;
	}
	R5Bytes orderBytes;
	DWORD error = 0;
	int status = variables.Get("BootOrder", orderBytes, &error);
	if (status < 0) {
		fprintf(stderr, "the firmware's BootOrder cannot be read (%lu): not "
			"a UEFI start?\n", error);
		return 1;
	}
	std::vector<uint16_t> order;
	if (!r5_efi_order_from_bytes(orderBytes, order)) {
		fprintf(stderr, "BootOrder is not a list\n");
		return 1;
	}

	// An entry in the order that already starts R5's loader on this
	// partition, with R5's description, is taken over; otherwise the
	// lowest number that is not in the order and does not exist.
	bool found = false;
	uint16_t number = 0;
	R5Bytes existing;
	for (size_t i = 0; i < order.size() && !found; i++) {
		R5Bytes value;
		if (variables.Get(r5_efi_option_name(order[i]), value) != 0)
			continue;
		if (is_r5_entry(value, option, node)) {
			found = true;
			number = order[i];
			existing = value;
		}
	}
	if (!found) {
		std::vector<bool> used(65536, false);
		for (size_t i = 0; i < order.size(); i++)
			used[order[i]] = true;
		uint32_t candidate = 0;
		while (true) {
			while (candidate <= 0xffff && used[candidate])
				candidate++;
			if (candidate > 0xffff) {
				fprintf(stderr, "no free start entry number\n");
				return 1;
			}
			R5Bytes value;
			int result = variables.Get(r5_efi_option_name(
				(uint16_t)candidate), value);
			if (result == 1)
				break;
			if (result < 0) {
				fprintf(stderr, "the firmware's variables cannot be read\n");
				return 1;
			}
			used[candidate] = true;
		}
		number = (uint16_t)candidate;
	}
	std::string optionName = r5_efi_option_name(number);

	std::vector<uint16_t> newOrder;
	R5Bytes newOrderBytes;
	if (!r5_efi_new_order(order, number, true, newOrder)
		|| !r5_efi_order_to_bytes(newOrder, newOrderBytes)) {
		fprintf(stderr, "BootOrder has no room\n");
		return 1;
	}
	R5Bytes bootNext;
	int bootNextStatus = variables.Get("BootNext", bootNext);
	if (bootNextStatus < 0) {
		fprintf(stderr, "the firmware's BootNext cannot be read\n");
		return 1;
	}
	journal.bootNextExisted = bootNextStatus == 0;
	journal.oldBootNext = bootNext;
	journal.entryWritten = true;
	journal.entryNumber = number;
	journal.entryMade = !found;
	journal.newEntry = option;
	journal.newNode.assign(node, node + sizeof(node));
	journal.oldEntry = existing;
	journal.orderExisted = status == 0;
	journal.oldOrder = orderBytes;
	journal.newOrder = newOrderBytes;
	if (!write_journal(journalPath, journal)) {
		fprintf(stderr, "cannot write the journal\n");
		return 1;
	}

	bool wroteOption = false;
	const char* failed = NULL;
	R5Bytes check;
	if (!found || existing != option) {
		if (!variables.Set(optionName, &option)
			|| variables.Get(optionName, check) != 0
			|| (check != option && !is_r5_entry(check, option, node))) {
			failed = optionName.c_str();
		}
		wroteOption = true;
	}
	if (failed == NULL && newOrderBytes != orderBytes
		&& (!variables.Set("BootOrder", &newOrderBytes)
			|| variables.Get("BootOrder", check) != 0
			|| check != newOrderBytes)) {
		failed = "BootOrder";
	}
	R5Bytes next(2);
	next[0] = number & 0xff;
	next[1] = number >> 8;
	if (failed == NULL && (!variables.Set("BootNext", &next)
			|| variables.Get("BootNext", check) != 0 || check != next)) {
		failed = "BootNext";
	}
	if (failed != NULL) {
		fprintf(stderr, "writing %s failed (%lu); putting the variables "
			"back\n", failed, GetLastError());
		bool back = variables.Set("BootNext",
			journal.bootNextExisted ? &journal.oldBootNext : NULL);
		back = variables.Set("BootOrder",
			journal.orderExisted ? &orderBytes : NULL) && back;
		if (wroteOption)
			back = variables.Set(optionName, found ? &existing : NULL) && back;
		if (!back) {
			// The journal still names the entry, for the undo.
			fprintf(stderr, "not every variable could be put back\n");
			return 1;
		}
		journal.entryWritten = false;
		write_journal(journalPath, journal);
		return 1;
	}

	printf("%s \"%s\" %s, first of %zu in BootOrder, BootNext %s\n",
		optionName.c_str(), R5_EFI_DESCRIPTION,
		found ? (wroteOption ? "updated" : "already there") : "added",
		newOrder.size(), optionName.c_str());
	printf("R5_BOOT_ENTRY=%s\n", optionName.c_str());
	return 0;
}


static int
undo(const char* journalPath, Variables& variables)
{
	// The journal is there before the first change; a loader that could not
	// be written took it back itself.
	DeleteFileA((std::string(journalPath) + ".new").c_str());
	if (!r5_file_there(journalPath)) {
		printf("No journal: nothing to undo\n");
		return 0;
	}
	Journal journal;
	if (!read_journal(journalPath, journal)) {
		fprintf(stderr, "cannot read the journal %s\n", journalPath);
		return 1;
	}
	int result = 0;
	if (journal.entryWritten) {
		if (variables.InFirmware() && !r5_firmware_enable_privilege()) {
			fprintf(stderr, "no privilege for the firmware's variables\n");
			return 1;
		}
		std::string optionName = r5_efi_option_name(journal.entryNumber);
		R5Bytes value;
		// Only while the entry with that number is R5's. Windows or the
		// firmware's own menu may have deleted it and given the number to
		// another system since.
		int status = variables.Get(optionName, value);
		if (status < 0) {
			fprintf(stderr, "%s cannot be read\n", optionName.c_str());
			return 1;
		}
		if (status == 0 && !(value == journal.newEntry
				|| (journal.newNode.size() == R5_EFI_HARD_DRIVE_NODE_SIZE
					&& is_r5_entry(value, journal.newEntry,
						&journal.newNode[0])))) {
			printf("%s is not R5's any more; left alone\n",
				optionName.c_str());
			journal.entryWritten = false;
		}
	}
	if (journal.entryWritten) {
		std::string optionName = r5_efi_option_name(journal.entryNumber);
		R5Bytes value;
		// BootNext only when it still points at R5.
		int status = variables.Get("BootNext", value);
		if (status < 0)
			result = 1;
		if (status == 0 && value.size() == 2
			&& (value[0] | (value[1] << 8)) == journal.entryNumber) {
			bool ok = journal.bootNextExisted
				? variables.Set("BootNext", &journal.oldBootNext)
				: variables.Set("BootNext", NULL);
			if (!ok)
				result = 1;
		}
		// The order as it was when nothing else changed it; otherwise only
		// R5's number taken out.
		R5Bytes orderBytes;
		status = variables.Get("BootOrder", orderBytes);
		if (status < 0)
			result = 1;
		if (status == 0) {
			R5Bytes restored;
			if (orderBytes == journal.newOrder)
				restored = journal.oldOrder;
			else {
				std::vector<uint16_t> order;
				std::vector<uint16_t> kept;
				if (!r5_efi_order_from_bytes(orderBytes, order)) {
					// Never write back a part of someone's list.
					fprintf(stderr, "BootOrder is not a list\n");
					return 1;
				}
				// An entry that was there before stays listed.
				for (size_t i = 0; i < order.size(); i++) {
					if (order[i] != journal.entryNumber || !journal.entryMade)
						kept.push_back(order[i]);
				}
				if (!r5_efi_order_to_bytes(kept, restored)) {
					fprintf(stderr, "BootOrder has no room\n");
					return 1;
				}
			}
			if (restored != orderBytes
				&& !variables.Set("BootOrder",
					restored.empty() ? NULL : &restored)) {
				result = 1;
			}
		}
		bool ok = journal.entryMade ? variables.Set(optionName, NULL)
			: journal.oldEntry.empty()
				|| variables.Set(optionName, &journal.oldEntry);
		if (!ok)
			result = 1;
		if (result == 0)
			printf("Start entry %s taken back\n", optionName.c_str());
	}
	if (journal.loaderWritten && !journal.espVolume.empty()) {
		if (!take_loader_back(journal))
			result = 1;
		if (result == 0)
			printf("Loader taken back\n");
	}
	if (result == 0)
		DeleteFileA(journalPath);
	return result;
}


/*!	Uninstall, steps 2 and 3 (docs/design/WINDOWS-SETUP.md, section 7),
	without a journal: every start entry that starts R5's loader on this
	EFI partition with R5's description (R5 Setup's or the stick
	installer's), taken out of BootOrder and BootNext; R5BootMenu and
	R5BootTry; and the folder EFI\R5. EFI\Microsoft and EFI\BOOT are not touched.
*/
static int
remove_r5(StorageSession& storage, char letter, Variables& variables)
{
	if (variables.InFirmware() && !r5_firmware_enable_privilege()) {
		fprintf(stderr, "no privilege for the firmware's variables\n");
		return 1;
	}
	Esp esp;
	if (find_esp(storage, letter, esp) != 0)
		return 1;
	uint8_t node[R5_EFI_HARD_DRIVE_NODE_SIZE];
	R5Bytes option;
	if (hard_drive_node(esp, node) != 0
		|| !r5_efi_build_load_option(node, R5_EFI_LOADER_PATH_X64,
			R5_EFI_DESCRIPTION, option)) {
		return 1;
	}
	R5Bytes orderBytes;
	std::vector<uint16_t> order;
	if (variables.Get("BootOrder", orderBytes) < 0
		|| (!orderBytes.empty()
			&& !r5_efi_order_from_bytes(orderBytes, order))) {
		fprintf(stderr, "the firmware's BootOrder cannot be read\n");
		return 1;
	}
	std::vector<uint16_t> candidates = order;
	for (uint32_t number = 0; number < kOptionSearchEnd; number++)
		candidates.push_back((uint16_t)number);

	std::vector<uint16_t> ours;
	for (size_t i = 0; i < candidates.size(); i++) {
		uint16_t number = candidates[i];
		if (std::find(ours.begin(), ours.end(), number) != ours.end())
			continue;
		R5Bytes value;
		int status = variables.Get(r5_efi_option_name(number), value);
		if (status < 0) {
			// Someone else's, most likely: not a reason to keep R5.
			fprintf(stderr, "%s cannot be read; left alone\n",
				r5_efi_option_name(number).c_str());
			continue;
		}
		if (status == 0 && is_r5_entry(value, option, node))
			ours.push_back(number);
	}

	// Out of the lists first, then the entries themselves: a stop halfway
	// leaves an entry nobody starts, not a list that names a missing one.
	std::vector<uint16_t> kept;
	for (size_t i = 0; i < order.size(); i++) {
		if (std::find(ours.begin(), ours.end(), order[i]) == ours.end())
			kept.push_back(order[i]);
	}
	if (kept.size() != order.size()) {
		R5Bytes keptBytes;
		if (!r5_efi_order_to_bytes(kept, keptBytes)
			|| !variables.Set("BootOrder",
				keptBytes.empty() ? NULL : &keptBytes)) {
			fprintf(stderr, "BootOrder cannot be written\n");
			return 1;
		}
	}
	R5Bytes next;
	if (variables.Get("BootNext", next) == 0 && next.size() == 2
		&& std::find(ours.begin(), ours.end(),
			(uint16_t)(next[0] | (next[1] << 8))) != ours.end()
		&& !variables.Set("BootNext", NULL)) {
		fprintf(stderr, "BootNext cannot be removed\n");
		return 1;
	}
	int result = 0;
	for (size_t i = 0; i < ours.size(); i++) {
		std::string name = r5_efi_option_name(ours[i]);
		if (variables.Set(name, NULL))
			printf("Start entry %s removed\n", name.c_str());
		else {
			fprintf(stderr, "%s cannot be removed\n", name.c_str());
			result = 1;
		}
	}
	if (result != 0) {
		// The loader stays while an entry still starts it.
		return result;
	}
	const char* const own[] = { kBootMenuName, kBootTryName };
	for (const char* name : own) {
		R5Bytes value;
		if (variables.Get(name, value, NULL, kR5VendorGuid) != 0)
			continue;
		if (variables.Set(name, NULL, kR5VendorGuid))
			printf("%s removed\n", name);
		else
			result = 1;
	}

	// EFI\R5 and what is in it: the loader, the one kept from before, a
	// half-written one. A folder inside is not R5's and stops the removal.
	std::string folder = esp.volume + "EFI\\" R5_EFI_LOADER_FOLDER;
	WIN32_FIND_DATAA entry;
	HANDLE find = FindFirstFileA((folder + "\\*").c_str(), &entry);
	if (find != INVALID_HANDLE_VALUE) {
		do {
			if (strcmp(entry.cFileName, ".") == 0
				|| strcmp(entry.cFileName, "..") == 0) {
				continue;
			}
			std::string path = folder + "\\" + entry.cFileName;
			if ((entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0
				|| !DeleteFileA(path.c_str())) {
				fprintf(stderr, "%s was not removed\n", path.c_str());
				result = 1;
			}
		} while (FindNextFileA(find, &entry));
		FindClose(find);
		if (!RemoveDirectoryA(folder.c_str()))
			result = 1;
		else
			printf("%s removed\n", folder.c_str());
	}
	if (result == 0) {
		printf("R5's start entries (%zu) and loader removed\n",
			ours.size());
	}
	return result;
}


/*!	Whether BootOrder lists R5's entry: 0, 1 when it doesn't, 2 when that
	cannot be read.
*/
static int
entered(StorageSession& storage, char letter, Variables& variables)
{
	Esp esp;
	uint8_t node[R5_EFI_HARD_DRIVE_NODE_SIZE];
	R5Bytes option;
	R5Bytes orderBytes;
	std::vector<uint16_t> order;
	if ((variables.InFirmware() && !r5_firmware_enable_privilege())
		|| find_esp(storage, letter, esp) != 0
		|| hard_drive_node(esp, node) != 0
		|| !r5_efi_build_load_option(node, R5_EFI_LOADER_PATH_X64,
			R5_EFI_DESCRIPTION, option)
		|| variables.Get("BootOrder", orderBytes) < 0
		|| (!orderBytes.empty()
			&& !r5_efi_order_from_bytes(orderBytes, order))) {
		fprintf(stderr, "the firmware's start entries cannot be read\n");
		return 2;
	}
	int result = 1;
	for (size_t i = 0; i < order.size(); i++) {
		R5Bytes value;
		int status = variables.Get(r5_efi_option_name(order[i]), value);
		if (status == 0 && is_r5_entry(value, option, node)) {
			printf("%s starts R5\n", r5_efi_option_name(order[i]).c_str());
			return 0;
		}
		if (status < 0)
			result = 2;
	}
	printf("No entry in BootOrder starts R5\n");
	return result;
}


static int
show_firmware()
{
	if (!r5_firmware_enable_privilege())
		printf("no privilege for the firmware's variables\n");
	Variables variables(NULL);
	R5Bytes order;
	DWORD error = 0;
	int status = variables.Get("BootOrder", order, &error);
	if (status != 0) {
		printf("The firmware's BootOrder cannot be read (%lu)\n", error);
		return 0;
	}
	std::vector<uint16_t> list;
	r5_efi_order_from_bytes(order, list);
	printf("The firmware's BootOrder has %zu entries:", list.size());
	for (size_t i = 0; i < list.size(); i++)
		printf(" %04X", list[i]);
	printf("\n");
	return 0;
}


static void
usage(const char* name)
{
	fprintf(stderr, "Usage: %s loader <R5 image> <drive letter> <journal>\n"
		"       %s entry <drive letter> <journal> [--variables <folder>]\n"
		"       %s undo <journal> [--variables <folder>]\n"
		"       %s remove <drive letter> [--variables <folder>]\n"
		"       %s entered <drive letter> [--variables <folder>]\n"
		"       %s firmware\n", name, name, name, name, name, name);
}


static char
drive_letter(const char* text)
{
	char letter = text[0];
	if (letter >= 'a' && letter <= 'z')
		letter = letter - 'a' + 'A';
	return letter >= 'A' && letter <= 'Z' && (text[1] == '\0'
		|| (text[1] == ':' && text[2] == '\0')) ? letter : 0;
}


}	// namespace


int
main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	if (argc < 2) {
		usage(argv[0]);
		return 2;
	}
	const char* command = argv[1];
	const char* folder = NULL;
	if (argc >= 4 && strcmp(argv[argc - 2], "--variables") == 0) {
		folder = argv[argc - 1];
		argc -= 2;
	}

	if (strcmp(command, "firmware") == 0 && argc == 2)
		return show_firmware();
	if (strcmp(command, "undo") == 0 && argc == 3) {
		Variables variables(folder);
		return undo(argv[2], variables);
	}

	StorageSession storage;
	if (storage.InitCheck() != 0) {
		fprintf(stderr, "%s\n", storage.LastError().c_str());
		return 1;
	}
	if (strcmp(command, "loader") == 0 && argc == 5 && folder == NULL) {
		char letter = drive_letter(argv[3]);
		if (letter == 0) {
			usage(argv[0]);
			return 2;
		}
		return write_loader(storage, argv[2], letter, argv[4]);
	}
	bool isEntered = strcmp(command, "entered") == 0;
	if ((isEntered || strcmp(command, "remove") == 0) && argc == 3) {
		char letter = drive_letter(argv[2]);
		if (letter == 0) {
			usage(argv[0]);
			return 2;
		}
		Variables variables(folder);
		return isEntered ? entered(storage, letter, variables)
			: remove_r5(storage, letter, variables);
	}
	if (strcmp(command, "entry") == 0 && argc == 4) {
		char letter = drive_letter(argv[2]);
		if (letter == 0) {
			usage(argv[0]);
			return 2;
		}
		Variables variables(folder);
		return write_entry(storage, letter, argv[3], variables);
	}
	usage(argv[0]);
	return 2;
}
