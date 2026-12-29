/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_EFI_BOOT_H
#define _R5_EFI_BOOT_H

/*!	R5's firmware start entry and its loader next to Windows, in plain C++
	so that R5 Setup for Windows (docs/design/WINDOWS-SETUP.md, section 6)
	writes the same bytes as the installer: the load option, the GPT search
	and the order of sudo_server's EfiBootEntry.cpp (distro/sudo), and the
	EFI folder names of libr5storage's system_check_esp_folder_name()
	(distro/storage/SystemCheck.cpp).

	sudo_server and libr5storage still have their own copies; until they
	use these (#5502), a change goes into both.

	The caller reads the disk and the firmware's variables; nothing here
	does I/O.
*/

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>


typedef std::vector<uint8_t> R5Bytes;

#define R5_EFI_DESCRIPTION			"R5 Operating System"
#define R5_EFI_LOADER_FOLDER		"R5"
#define R5_EFI_LOADER_NAME_X64		"R5X64.EFI"
#define R5_EFI_LOADER_PATH_X64		"\\EFI\\R5\\R5X64.EFI"
#define R5_EFI_HARD_DRIVE_NODE_SIZE	42
#define R5_EFI_MAX_OPTION			4096
#define R5_EFI_MAX_ORDER_ENTRIES	2048

/*!	The EFI system partition's type, as text. */
#define R5_ESP_PARTITION_GUID_STRING \
	"{c12a7328-f81f-11d2-ba4b-00a0c93ec93b}"


/*!	Whether a folder in EFI/ holds the start files of a system: not BOOT,
	R5, Haiku or a computer maker's tools (case does not matter, as on
	FAT).
*/
bool	r5_esp_folder_is_system(const char* folder);

/*!	"\EFI\R5\R5X64.EFI": printable ASCII, a leading backslash, no "/" and
	no "..". */
bool	r5_efi_valid_loader_path(const char* path);

/*!	A firmware menu line: printable ASCII, 1 to 64 characters. */
bool	r5_efi_valid_description(const char* description);

/*!	CRC-32 as GPT uses it. */
uint32_t r5_gpt_crc32(const uint8_t* data, size_t size);

/*!	The GPT header in \a header (one block of \a blockSize bytes, read
	from \a headerBlock). Fails unless its CRC matches and it names that
	block; gives where the table is and how big. 0 or -1.
*/
int		r5_gpt_check_header(const uint8_t* header, uint32_t blockSize,
			uint64_t headerBlock, uint64_t& entriesBlock, uint32_t& count,
			uint32_t& entrySize);

/*!	The hard drive device path node for the partition from \a startBlock
	for \a blockCount blocks in the GPT table \a entries (whose CRC is
	\a entriesCRC): its entry number, its unique GUID as the signature.
	0, -1 when the table or the partition is not found, -2 when the
	partition is not an EFI system partition.
*/
int		r5_efi_gpt_hard_drive_node(const uint8_t* entries, uint32_t count,
			uint32_t entrySize, uint32_t entriesCRC, uint64_t startBlock,
			uint64_t blockCount, uint8_t node[R5_EFI_HARD_DRIVE_NODE_SIZE]);

/*!	The load option: LOAD_OPTION_ACTIVE, \a description, the hard drive
	node, the file path node of \a loaderPath, the end node. */
bool	r5_efi_build_load_option(
			const uint8_t node[R5_EFI_HARD_DRIVE_NODE_SIZE],
			const char* loaderPath, const char* description, R5Bytes& option);

/*!	The device path list of a load option; false when the bytes are not
	one. */
bool	r5_efi_option_path_list(const R5Bytes& option, size_t& offset,
			size_t& size);

/*!	Whether \a option starts \a loaderPath on the partition of \a node. The
	firmware may keep a longer form of the path that was written, with the
	controller in front of the hard drive node: the partition's GUID and the
	file decide, not the bytes. Case does not matter in the file, as on FAT.
*/
bool	r5_efi_option_starts(const R5Bytes& option,
			const uint8_t node[R5_EFI_HARD_DRIVE_NODE_SIZE],
			const char* loaderPath);

/*!	Whether two load options have the same description. */
bool	r5_efi_same_description(const R5Bytes& a, const R5Bytes& b);

/*!	"Boot0003" for 3; and back. */
std::string r5_efi_option_name(uint16_t number);
bool	r5_efi_is_option_name(const char* name, uint16_t& number);

/*!	BootOrder's bytes and back; false when they are not a list or do not
	fit. */
bool	r5_efi_order_from_bytes(const R5Bytes& bytes,
			std::vector<uint16_t>& order);
bool	r5_efi_order_to_bytes(const std::vector<uint16_t>& order,
			R5Bytes& bytes);

/*!	The new order of add_boot_entry(): \a number first when \a first,
	then every other entry as it was; otherwise an entry already listed
	keeps its place and a new one goes to the end. False when it does not
	fit (nothing is ever dropped).
*/
bool	r5_efi_new_order(const std::vector<uint16_t>& oldOrder,
			uint16_t number, bool first, std::vector<uint16_t>& newOrder);


#endif	// _R5_EFI_BOOT_H
