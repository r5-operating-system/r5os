/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_BOOT_MENU_H
#define _R5_BOOT_MENU_H


/*!	The boot menu's default and wait time next to another operating system:
	the EFI variable R5BootMenu under R5's own vendor GUID (owner, 14 Dec
	2026; docs/design/INSTALLER.md, section 14, B3 and B6). The boot loader
	reads it; without it, or when it is not valid, the menu starts Windows
	after 10 seconds. Settings writes it later (#4992), through the efi_vars
	driver and sudo_server; nothing writes it yet.

	This header is shared by the boot loader and, later, the efi_vars driver
	and sudo_server. It uses no library call, so it builds in all three.
*/


#include <SupportDefs.h>

#include "r5_boot_try.h"
	// R5_VENDOR_GUID_INIT


#define R5_BOOT_MENU_NAME		"R5BootMenu"

// Non-volatile, boot service and runtime access, like R5BootTry.
#define R5_BOOT_MENU_ATTRIBUTES	(0x00000001 | 0x00000002 | 0x00000004)

#define R5_BOOT_MENU_MAGIC		0x4d423552	// "R5BM" in memory order
#define R5_BOOT_MENU_VERSION	1

enum {
	// The other operating system found on the disk R5 started from
	// (Windows).
	R5_BOOT_MENU_DEFAULT_OTHER	= 0,
	R5_BOOT_MENU_DEFAULT_R5		= 1
};

#define R5_BOOT_MENU_DEFAULT_TIMEOUT	10
#define R5_BOOT_MENU_MAX_TIMEOUT		60

// Little-endian, the byte order of every R5 target. Exactly this size.
typedef struct r5_boot_menu {
	uint32	magic;
	uint16	version;
	uint16	size;
		// sizeof(r5_boot_menu), 16
	uint8	default_system;
		// R5_BOOT_MENU_DEFAULT_*
	uint8	timeout;
		// seconds, 1 to R5_BOOT_MENU_MAX_TIMEOUT
	uint16	reserved0;
	uint32	reserved1;
} r5_boot_menu;

typedef char _r5_boot_menu_size_check[sizeof(r5_boot_menu) == 16 ? 1 : -1];


/*!	True when "data" is a whole, well-formed R5BootMenu of this version.
	Everyone who reads or writes the variable checks with this.
*/
static inline bool
r5_boot_menu_valid(const void* data, size_t size)
{
	if (data == NULL || size != sizeof(r5_boot_menu))
		return false;
	const r5_boot_menu* menu = (const r5_boot_menu*)data;
	return menu->magic == R5_BOOT_MENU_MAGIC
		&& menu->version == R5_BOOT_MENU_VERSION
		&& menu->size == sizeof(r5_boot_menu)
		&& (menu->default_system == R5_BOOT_MENU_DEFAULT_OTHER
			|| menu->default_system == R5_BOOT_MENU_DEFAULT_R5)
		&& menu->timeout >= 1 && menu->timeout <= R5_BOOT_MENU_MAX_TIMEOUT
		&& menu->reserved0 == 0 && menu->reserved1 == 0;
}


/*!	Fills "menu" with the default: the other system, 10 seconds. */
static inline void
r5_boot_menu_set_default(r5_boot_menu* menu)
{
	uint8* bytes = (uint8*)menu;
	for (size_t i = 0; i < sizeof(r5_boot_menu); i++)
		bytes[i] = 0;
	menu->magic = R5_BOOT_MENU_MAGIC;
	menu->version = R5_BOOT_MENU_VERSION;
	menu->size = sizeof(r5_boot_menu);
	menu->default_system = R5_BOOT_MENU_DEFAULT_OTHER;
	menu->timeout = R5_BOOT_MENU_DEFAULT_TIMEOUT;
}


#endif	// _R5_BOOT_MENU_H
