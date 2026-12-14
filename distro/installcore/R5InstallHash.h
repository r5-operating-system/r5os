/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_INSTALL_HASH_H
#define _R5_INSTALL_HASH_H

/*!	The password hash of an account: what BSecurityKit::BPasswordHash::
	Hash() with DefaultParameters() writes (distro/security/PasswordHash.cpp,
	R5Security.h), "$argon2id$v=19$m=65536,t=3,p=1$<salt>$<hash>" with a
	16-byte salt, a 32-byte hash and base64 without padding, through the
	same Monocypher. Plain C++: R5 Setup for Windows makes the same hash.

	The caller gives the random salt (Windows: BCryptGenRandom()). The work
	area (64 MiB) and the derived bytes are wiped before return. BPasswordHash
	still has its own copy of the encoding; until it uses this (#5502), a
	change goes into both.
*/

#include <stddef.h>
#include <stdint.h>

#include <string>


#define R5_HASH_MEMORY_KIB		65536
#define R5_HASH_PASSES			3
#define R5_HASH_LANES			1
#define R5_HASH_SALT_SIZE		16
#define R5_HASH_SIZE			32


/*!	Returns 0, or -1 when the work area cannot be allocated. */
int		r5_install_hash_password(const char* password, size_t length,
			const uint8_t salt[R5_HASH_SALT_SIZE], std::string& encoded);

/*!	Whether \a encoded, in the form above with the default parameters, is
	the hash of \a password.
*/
bool	r5_install_check_password(const char* password, size_t length,
			const std::string& encoded);


#endif	// _R5_INSTALL_HASH_H
