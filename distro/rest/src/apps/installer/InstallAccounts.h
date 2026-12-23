/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef INSTALL_ACCOUNTS_H
#define INSTALL_ACCOUNTS_H


#include <sys/types.h>

#include <SupportDefs.h>

class BMessage;
class BPath;


/*!	The account files of a volume that is not running: the new R5 and the
	recovery partition. "root" is the root of that volume.
*/


extern const char* const kR5ShadowPath;


status_t	r5_write_text_file(const BPath& root, const char* path,
				const char* text, mode_t mode);
status_t	r5_lock_empty_passwords(const BPath& root);
status_t	r5_write_locked_shadow(const BPath& source, const BPath& target);
status_t	r5_reset_recovery_accounts(const BPath& root);
status_t	r5_create_account(const BPath& targetDirectory,
				const BMessage& choices);


#endif	// INSTALL_ACCOUNTS_H
