/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_FIRMWARE_H
#define R5_FIRMWARE_H


/*!	The UEFI firmware as Windows shows it, shared by r5-start and r5-check.
*/

// EFI_GLOBAL_VARIABLE, as Windows' variable calls want it.
#define R5_EFI_GLOBAL_GUID_W	L"{8BE4DF61-93CA-11D2-AA0D-00E098032B8C}"


/*!	SeSystemEnvironmentPrivilege, which the variable calls need:
	administrators have it, off by default.
*/
bool	r5_firmware_enable_privilege();

/*!	The firmware's SecureBoot variable (the same as Confirm-SecureBootUEFI):
	1 on, 0 off, -1 when it cannot be read (no UEFI, or no privilege).
*/
int		r5_firmware_secure_boot();


#endif	// R5_FIRMWARE_H
