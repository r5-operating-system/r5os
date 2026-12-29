/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// For host tests only (scripts/net-host/README.md): the build computer has no
// headers of OpenSSL.
#ifndef _NET_HOST_SHA_H
#define _NET_HOST_SHA_H


#include <stddef.h>


#define SHA256_DIGEST_LENGTH 32


unsigned char*	SHA256(const unsigned char* data, size_t size,
					unsigned char* digest);


#endif	// _NET_HOST_SHA_H
