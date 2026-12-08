/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_BOOT_TRY_H
#define _R5_BOOT_TRY_H


/*!	The boot counter: the EFI variable R5BootTry under R5's own vendor GUID.
	The contract is docs/BOOT-TRY.md. The update service arms it before it
	restarts into a new build, the boot loader counts it down at every start
	and falls back to the previous package state when the new build did not
	confirm, and the update service confirms a start that reached Sign in.

	This header is shared by the boot loader, the efi_vars driver and
	sudo_server. It uses no library call, so it builds in all three.
*/


#include <SupportDefs.h>


#define R5_BOOT_TRY_NAME		"R5BootTry"

// 83004fc5-24e6-4807-a24b-1f64ea99fee0, R5's own vendor GUID (made for this
// variable on 8 Dec 2026). The initializer fits efi_guid (boot loader) and
// efi_vendor_guid (<EFI.h>): the field layout of the UEFI specification.
#define R5_VENDOR_GUID_INIT		{ 0x83004fc5, 0x24e6, 0x4807, \
	{ 0xa2, 0x4b, 0x1f, 0x64, 0xea, 0x99, 0xfe, 0xe0 } }

// Non-volatile, boot service and runtime access, like every boot variable.
#define R5_BOOT_TRY_ATTRIBUTES	(0x00000001 | 0x00000002 | 0x00000004)

#define R5_BOOT_TRY_MAGIC		0x54423552	// "R5BT" in memory order
#define R5_BOOT_TRY_VERSION		1
#define R5_BOOT_TRY_STATE_SIZE	64

enum {
	// A new build is on trial: start the newest package state while
	// "tries_left" is not 0, then fall back.
	R5_BOOT_TRY_MODE_TRY		= 1,
	// The new build did not confirm: start "fallback_state" at every start,
	// until the update service arms a newer build.
	R5_BOOT_TRY_MODE_FELL_BACK	= 2
};

// What the loader starts (r5_boot_try_next()).
enum {
	R5_BOOT_TRY_START_NEWEST	= 0,
	R5_BOOT_TRY_START_FALLBACK	= 1,
	// Two failed starts in a row, the fall-back included. Reserved for the
	// recovery partition (docs/design/INSTALLER.md, section 16); until that
	// exists the loader starts the fall-back state.
	R5_BOOT_TRY_START_RECOVERY	= 2
};

// Little-endian, the byte order of every R5 target. Exactly this size.
typedef struct r5_boot_try {
	uint32	magic;
	uint16	version;
	uint16	size;
		// sizeof(r5_boot_try), 80
	uint8	mode;
	uint8	tries_left;
	uint8	failed_starts;
		// starts since the last confirmed one; the loader adds one at
		// every start it handles, a confirmation sets it to 0
	uint8	reserved0;
	uint32	reserved1;
	char	fallback_state[R5_BOOT_TRY_STATE_SIZE];
		// "state_..." in system/packages/administrative, terminated
} r5_boot_try;

typedef char _r5_boot_try_size_check[sizeof(r5_boot_try) == 80 ? 1 : -1];


/*!	A package state name as package_daemon makes them
	("state_2026-12-08_14:05:31", maybe with "-1"): "state_" and then only
	letters, digits, '_', '-' and ':'. No '/', no '.', terminated.
*/
static inline bool
r5_boot_try_state_name_valid(const char* name, size_t bufferSize)
{
	static const char kPrefix[] = "state_";
	size_t length = 0;
	while (length < bufferSize && name[length] != '\0')
		length++;
	if (length == bufferSize || length <= sizeof(kPrefix) - 1)
		return false;
	for (size_t i = 0; i < sizeof(kPrefix) - 1; i++) {
		if (name[i] != kPrefix[i])
			return false;
	}
	for (size_t i = sizeof(kPrefix) - 1; i < length; i++) {
		char c = name[i];
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
				|| (c >= '0' && c <= '9') || c == '_' || c == '-'
				|| c == ':')) {
			return false;
		}
	}
	return true;
}


/*!	True when "data" is a whole, well-formed R5BootTry of this version.
	Everyone who reads or writes the variable checks with this.
*/
static inline bool
r5_boot_try_valid(const void* data, size_t size)
{
	if (data == NULL || size != sizeof(r5_boot_try))
		return false;
	const r5_boot_try* bootTry = (const r5_boot_try*)data;
	if (bootTry->magic != R5_BOOT_TRY_MAGIC
		|| bootTry->version != R5_BOOT_TRY_VERSION
		|| bootTry->size != sizeof(r5_boot_try)
		|| bootTry->reserved0 != 0 || bootTry->reserved1 != 0) {
		return false;
	}
	if (bootTry->mode != R5_BOOT_TRY_MODE_TRY
		&& bootTry->mode != R5_BOOT_TRY_MODE_FELL_BACK) {
		return false;
	}
	return r5_boot_try_state_name_valid(bootTry->fallback_state,
		sizeof(bootTry->fallback_state));
}


/*!	Fills "bootTry" for a new trial: start the newest state once, then fall
	back to "fallbackState". False when the name is not a state name.
*/
static inline bool
r5_boot_try_arm(r5_boot_try* bootTry, const char* fallbackState)
{
	uint8* bytes = (uint8*)bootTry;
	for (size_t i = 0; i < sizeof(r5_boot_try); i++)
		bytes[i] = 0;
	size_t i = 0;
	for (; i < R5_BOOT_TRY_STATE_SIZE - 1 && fallbackState[i] != '\0'; i++)
		bootTry->fallback_state[i] = fallbackState[i];
	if (fallbackState[i] != '\0')
		return false;
	bootTry->magic = R5_BOOT_TRY_MAGIC;
	bootTry->version = R5_BOOT_TRY_VERSION;
	bootTry->size = sizeof(r5_boot_try);
	bootTry->mode = R5_BOOT_TRY_MODE_TRY;
	bootTry->tries_left = 1;
	bootTry->failed_starts = 0;
	return r5_boot_try_valid(bootTry, sizeof(r5_boot_try));
}


/*!	The loader's rule (docs/BOOT-TRY.md, "The loader"). "bootTry" is a
	valid variable; it gets the value to write back before the start.
	Returns what to start.
*/
static inline int
r5_boot_try_next(r5_boot_try* bootTry)
{
	uint8 failedBefore = bootTry->failed_starts;
	if (bootTry->failed_starts < 255)
		bootTry->failed_starts++;

	if (bootTry->mode == R5_BOOT_TRY_MODE_TRY) {
		if (bootTry->tries_left > 0) {
			bootTry->tries_left--;
			return R5_BOOT_TRY_START_NEWEST;
		}
		bootTry->mode = R5_BOOT_TRY_MODE_FELL_BACK;
		return R5_BOOT_TRY_START_FALLBACK;
	}

	// R5_BOOT_TRY_MODE_FELL_BACK
	if (failedBefore >= 2)
		return R5_BOOT_TRY_START_RECOVERY;
	return R5_BOOT_TRY_START_FALLBACK;
}


#ifdef _BOOT_MODE
// The boot loader's platform part. EFI reads and writes the firmware
// variable; every other platform has none (B_UNSUPPORTED), and the loader
// then starts as it always did.
extern "C" status_t platform_r5_boot_try_get(r5_boot_try* bootTry);
extern "C" status_t platform_r5_boot_try_set(const r5_boot_try* bootTry);
#endif


#endif	// _R5_BOOT_TRY_H
