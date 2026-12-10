/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_SETTINGS_HOST_NAME_H
#define R5_SETTINGS_HOST_NAME_H


#include <SupportDefs.h>


// Saves the computer's name (Information and Discovery). As uid 0 this is
// sethostname(). Otherwise Login writes network/hostname for this program
// while the lock is open: the folder is root's (#4786), so sethostname()
// itself fails for the administrator.
status_t	settings_set_host_name(const char* name);


#endif	// R5_SETTINGS_HOST_NAME_H
