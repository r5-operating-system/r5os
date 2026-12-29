/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "R5EfiBoot.h"

#include <stdio.h>
#include <string.h>


static const uint32_t kLoadOptionActive = 0x00000001;
static const size_t kMaxLoaderPath = 255;
static const size_t kMaxDescription = 64;

// C12A7328-F81F-11D2-BA4B-00A0C93EC93B as stored in a GPT entry
static const uint8_t kEspTypeGuid[16] = { 0x28, 0x73, 0x2a, 0xc1, 0x1f, 0xf8,
	0xd2, 0x11, 0xba, 0x4b, 0x00, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b };


static uint16_t
read16(const uint8_t* p)
{
	return (uint16_t)(p[0] | (p[1] << 8));
}


static uint32_t
read32(const uint8_t* p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16)
		| ((uint32_t)p[3] << 24);
}


static uint64_t
read64(const uint8_t* p)
{
	return read32(p) | ((uint64_t)read32(p + 4) << 32);
}


static void
write16(uint8_t* p, uint16_t value)
{
	p[0] = value & 0xff;
	p[1] = (value >> 8) & 0xff;
}


static void
write32(uint8_t* p, uint32_t value)
{
	for (int i = 0; i < 4; i++)
		p[i] = (value >> (8 * i)) & 0xff;
}


static void
write64(uint8_t* p, uint64_t value)
{
	write32(p, (uint32_t)value);
	write32(p + 4, (uint32_t)(value >> 32));
}


static bool
append(R5Bytes& bytes, const void* data, size_t length)
{
	if (bytes.size() + length > R5_EFI_MAX_OPTION)
		return false;
	const uint8_t* p = (const uint8_t*)data;
	bytes.insert(bytes.end(), p, p + length);
	return true;
}


/*!	ASCII to UCS-2, terminated. */
static bool
append_ucs2(R5Bytes& bytes, const char* text)
{
	for (const char* c = text; ; c++) {
		uint8_t unit[2] = { (uint8_t)*c, 0 };
		if (!append(bytes, unit, 2))
			return false;
		if (*c == '\0')
			return true;
	}
}


static bool
same_case_insensitive(const char* a, const char* b)
{
	for (; *a != '\0' && *b != '\0'; a++, b++) {
		char ca = *a >= 'A' && *a <= 'Z' ? *a - 'A' + 'a' : *a;
		char cb = *b >= 'A' && *b <= 'Z' ? *b - 'A' + 'a' : *b;
		if (ca != cb)
			return false;
	}
	return a[0] == b[0];
}


bool
r5_esp_folder_is_system(const char* folder)
{
	static const char* const kNoSystem[] = {
		"BOOT", "R5", "Haiku", "HP", "Dell", "Lenovo", "ASUS", "Acer",
		"MSI", "Toshiba", "Fujitsu", "tools", "Boot"
	};
	for (size_t i = 0; i < sizeof(kNoSystem) / sizeof(kNoSystem[0]); i++) {
		if (same_case_insensitive(folder, kNoSystem[i]))
			return false;
	}
	return true;
}


bool
r5_efi_valid_loader_path(const char* path)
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


bool
r5_efi_valid_description(const char* description)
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


uint32_t
r5_gpt_crc32(const uint8_t* data, size_t size)
{
	uint32_t crc = 0xffffffff;
	for (size_t i = 0; i < size; i++) {
		crc ^= data[i];
		for (int bit = 0; bit < 8; bit++)
			crc = (crc >> 1) ^ (0xedb88320 & (0 - (crc & 1)));
	}
	return ~crc;
}


int
r5_gpt_check_header(const uint8_t* header, uint32_t blockSize,
	uint64_t headerBlock, uint64_t& entriesBlock, uint32_t& count,
	uint32_t& entrySize)
{
	if (memcmp(header, "EFI PART", 8) != 0)
		return -1;
	uint32_t headerSize = read32(header + 12);
	if (headerSize < 92 || headerSize > blockSize)
		return -1;
	std::vector<uint8_t> copy(header, header + headerSize);
	uint32_t headerCRC = read32(&copy[16]);
	write32(&copy[16], 0);
	if (r5_gpt_crc32(&copy[0], headerSize) != headerCRC
		|| read64(header + 24) != headerBlock) {
		return -1;
	}
	entriesBlock = read64(header + 72);
	count = read32(header + 80);
	entrySize = read32(header + 84);
	if (count == 0 || count > 1024 || entrySize < 128 || entrySize > 4096
		|| entrySize % 8 != 0) {
		return -1;
	}
	return 0;
}


int
r5_efi_gpt_hard_drive_node(const uint8_t* entries, uint32_t count,
	uint32_t entrySize, uint32_t entriesCRC, uint64_t startBlock,
	uint64_t blockCount, uint8_t node[R5_EFI_HARD_DRIVE_NODE_SIZE])
{
	if (r5_gpt_crc32(entries, (size_t)count * entrySize) != entriesCRC)
		return -1;

	memset(node, 0, R5_EFI_HARD_DRIVE_NODE_SIZE);
	node[0] = 4;		// media device path
	node[1] = 1;		// hard drive
	write16(node + 2, R5_EFI_HARD_DRIVE_NODE_SIZE);
	write64(node + 8, startBlock);
	write64(node + 16, blockCount);

	for (uint32_t i = 0; i < count; i++) {
		const uint8_t* entry = entries + (size_t)i * entrySize;
		uint64_t first = read64(entry + 32);
		uint64_t last = read64(entry + 40);
		if (first != startBlock || last < first
			|| last - first + 1 != blockCount) {
			continue;
		}
		if (memcmp(entry, kEspTypeGuid, 16) != 0)
			return -2;
		write32(node + 4, i + 1);
		memcpy(node + 24, entry + 16, 16);
		node[40] = 2;	// GPT
		node[41] = 2;	// GUID signature
		return 0;
	}
	return -1;
}


bool
r5_efi_build_load_option(const uint8_t node[R5_EFI_HARD_DRIVE_NODE_SIZE],
	const char* loaderPath, const char* description, R5Bytes& option)
{
	option.clear();
	if (!r5_efi_valid_loader_path(loaderPath)
		|| !r5_efi_valid_description(description)) {
		return false;
	}

	R5Bytes file;
	uint8_t header[4] = { 4, 4, 0, 0 };	// media device path, file path
	write16(header + 2, (uint16_t)(4 + (strlen(loaderPath) + 1) * 2));
	if (!append(file, header, 4) || !append_ucs2(file, loaderPath))
		return false;

	static const uint8_t kEnd[4] = { 0x7f, 0xff, 4, 0 };
	uint8_t head[6];
	write32(head, kLoadOptionActive);
	write16(head + 4, (uint16_t)(R5_EFI_HARD_DRIVE_NODE_SIZE + file.size()
		+ sizeof(kEnd)));
	return append(option, head, sizeof(head))
		&& append_ucs2(option, description)
		&& append(option, node, R5_EFI_HARD_DRIVE_NODE_SIZE)
		&& append(option, &file[0], file.size())
		&& append(option, kEnd, sizeof(kEnd));
}


bool
r5_efi_option_path_list(const R5Bytes& option, size_t& _offset,
	size_t& _size)
{
	if (option.size() < 6)
		return false;
	size_t listSize = read16(&option[4]);
	size_t offset = 6;
	while (true) {
		if (offset + 2 > option.size())
			return false;
		bool end = read16(&option[offset]) == 0;
		offset += 2;
		if (end)
			break;
	}
	if (offset + listSize > option.size())
		return false;
	_offset = offset;
	_size = listSize;
	return true;
}


bool
r5_efi_option_starts(const R5Bytes& option,
	const uint8_t node[R5_EFI_HARD_DRIVE_NODE_SIZE], const char* loaderPath)
{
	size_t offset;
	size_t size;
	if (!r5_efi_option_path_list(option, offset, size))
		return false;

	bool partition = false;
	std::string file;
	size_t end = offset + size;
	while (offset + 4 <= end) {
		const uint8_t* current = &option[offset];
		size_t length = read16(current + 2);
		if (length < 4 || length > end - offset)
			return false;
		if (current[0] == 0x7f)
			break;
		if (current[0] == 4 && current[1] == 1) {
			// The signature type (GUID) and the partition's GUID
			partition = length == R5_EFI_HARD_DRIVE_NODE_SIZE
				&& current[41] == 2
				&& memcmp(current + 24, node + 24, 16) == 0;
			file.clear();
		} else if (current[0] == 4 && current[1] == 4) {
			// The path may be spread over several nodes.
			if (!file.empty() && file[file.size() - 1] != '\\')
				file += '\\';
			for (size_t i = 4; i + 1 < length; i += 2) {
				uint16_t unit = read16(current + i);
				if (unit == 0)
					break;
				if (unit > 0x7e)
					return false;
				if (unit == '\\' && !file.empty()
					&& file[file.size() - 1] == '\\') {
					continue;
				}
				file += (char)unit;
			}
		}
		offset += length;
	}
	return partition && same_case_insensitive(file.c_str(), loaderPath);
}


static bool
option_description(const R5Bytes& option, size_t& _size)
{
	if (option.size() < 6)
		return false;
	size_t offset = 6;
	while (true) {
		if (offset + 2 > option.size())
			return false;
		if (read16(&option[offset]) == 0)
			break;
		offset += 2;
	}
	_size = offset - 6;
	return true;
}


bool
r5_efi_same_description(const R5Bytes& a, const R5Bytes& b)
{
	size_t sizeA;
	size_t sizeB;
	return option_description(a, sizeA) && option_description(b, sizeB)
		&& sizeA == sizeB && memcmp(&a[6], &b[6], sizeA) == 0;
}


std::string
r5_efi_option_name(uint16_t number)
{
	char name[16];
	snprintf(name, sizeof(name), "Boot%04X", number);
	return name;
}


bool
r5_efi_is_option_name(const char* name, uint16_t& _number)
{
	if (strncmp(name, "Boot", 4) != 0 || strlen(name) != 8)
		return false;
	uint16_t number = 0;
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
	_number = number;
	return true;
}


bool
r5_efi_order_from_bytes(const R5Bytes& bytes, std::vector<uint16_t>& order)
{
	order.clear();
	if (bytes.size() % 2 != 0 || bytes.size() / 2 > R5_EFI_MAX_ORDER_ENTRIES)
		return false;
	for (size_t i = 0; i < bytes.size(); i += 2)
		order.push_back(read16(&bytes[i]));
	return true;
}


bool
r5_efi_order_to_bytes(const std::vector<uint16_t>& order, R5Bytes& bytes)
{
	bytes.clear();
	if (order.size() * 2 > R5_EFI_MAX_OPTION)
		return false;
	for (size_t i = 0; i < order.size(); i++) {
		uint8_t entry[2];
		write16(entry, order[i]);
		bytes.insert(bytes.end(), entry, entry + 2);
	}
	return true;
}


bool
r5_efi_new_order(const std::vector<uint16_t>& oldOrder, uint16_t number,
	bool first, std::vector<uint16_t>& newOrder)
{
	newOrder.clear();
	if (first)
		newOrder.push_back(number);
	bool listed = false;
	for (size_t i = 0; i < oldOrder.size(); i++) {
		if (oldOrder[i] == number) {
			listed = true;
			if (first)
				continue;
		}
		newOrder.push_back(oldOrder[i]);
	}
	if (!first && !listed)
		newOrder.push_back(number);
	// sudo_server's buffer holds 2048 entries and one more for R5's.
	return newOrder.size() <= R5_EFI_MAX_ORDER_ENTRIES + 1
		&& newOrder.size() * 2 <= R5_EFI_MAX_OPTION;
}
