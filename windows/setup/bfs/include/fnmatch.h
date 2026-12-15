/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_WIN_FNMATCH_H
#define R5_WIN_FNMATCH_H

/*!	<fnmatch.h> for the Windows build of fs_shell (EntryFilter.h, used by
	command_cp). fnmatch() is in win_host.cpp: '*', '?' and '[...]'.
*/

#define FNM_NOMATCH		1
#define FNM_NOESCAPE	0x01
#define FNM_PATHNAME	0x02
#define FNM_PERIOD		0x04

#ifdef __cplusplus
extern "C" {
#endif

int	fnmatch(const char* pattern, const char* string, int flags);

#ifdef __cplusplus
}
#endif

#endif	// R5_WIN_FNMATCH_H
