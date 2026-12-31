/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Which files in /boot/system/settings/kernel/drivers Login changes for an
 * administrator (kMsgAdminWriteMachineFile). scripts/check-pre-stick.py builds it on
 * a PC, to run the tools of a stick as somebody who is not root.
 */
#ifndef MACHINE_FILES_H
#define MACHINE_FILES_H


#include <string.h>


/*!	The settings files of the stick tools (boot-next, intel-next and so on, through
	r5-machine-file), and the marks of a graphics driver's own starts
	("<settings>_..._start" and "_start_try", StartCheck.h and VideoStart.h of the GPU
	drivers). A mark may only be removed: then the driver tries again.
*/
static inline bool
is_driver_file_allowed(const char* leaf, bool remove)
{
	static const char* const kSettings[] = {
		"radeon_hd", "radeon_hd_display_core_once", "kernel", "mt7922wifi",
		"cs35l41", "intel_extreme"
	};
	for (size_t i = 0; i < sizeof(kSettings) / sizeof(kSettings[0]); i++) {
		if (strcmp(leaf, kSettings[i]) == 0)
			return true;
	}

	if (!remove || strchr(leaf, '/') != NULL
		|| (strncmp(leaf, "radeon_hd_", 10) != 0
			&& strncmp(leaf, "intel_extreme_", 14) != 0))
		return false;
	static const char* const kEnds[] = { "_start", "_start_try" };
	const size_t length = strlen(leaf);
	for (size_t i = 0; i < sizeof(kEnds) / sizeof(kEnds[0]); i++) {
		const size_t end = strlen(kEnds[i]);
		if (length > end && strcmp(leaf + length - end, kEnds[i]) == 0)
			return true;
	}
	return false;
}


#endif	// MACHINE_FILES_H
