/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef INSTALL_SETTINGS_H
#define INSTALL_SETTINGS_H


#include <SupportDefs.h>

class BMessage;
class BPath;


/*!	What an install writes into the settings of the new R5: language,
	keyboard, Wi-Fi, and the clock. "targetDirectory" is the root of the new
	volume.
*/
status_t	r5_copy_file(const char* sourcePath, const char* targetPath);
status_t	r5_carry_settings(const BPath& targetDirectory, const char* login);
void		r5_read_clock(const BPath& root, BMessage& choices);
status_t	r5_set_clock(const BPath& targetDirectory, const BMessage& choices);


#endif	// INSTALL_SETTINGS_H
