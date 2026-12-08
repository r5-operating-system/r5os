/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Ed25519 (RFC 8032) signatures for the R5 update service
 * (docs/design/X1-TEST-UPDATER.md, "Transport and trust"). The work is done by
 * Monocypher 4.0.2's optional Ed25519 file, compiled unchanged.
 */


#include "R5Security.h"

#include "monocypher/monocypher.h"
#include "monocypher/monocypher-ed25519.h"


extern "C" status_t
r5_security_ed25519_verify(const uint8* publicKey, const void* data,
	size_t size, const uint8* signature)
{
	if (publicKey == NULL || signature == NULL || (data == NULL && size != 0))
		return B_BAD_VALUE;

	static const uint8 kEmpty = 0;
	if (crypto_ed25519_check(signature, publicKey,
			data != NULL ? (const uint8*)data : &kEmpty, size) != 0) {
		return B_NOT_ALLOWED;
	}
	return B_OK;
}


extern "C" status_t
r5_security_ed25519_key_pair(uint8* secretKey, uint8* publicKey)
{
	if (secretKey == NULL || publicKey == NULL)
		return B_BAD_VALUE;

	uint8 seed[32];
	status_t status = BSecurityKit::BRandom::Fill(seed, sizeof(seed));
	if (status != B_OK) {
		crypto_wipe(seed, sizeof(seed));
		return status;
	}

	// Monocypher wipes the seed; the secret key is the seed followed by the
	// public key, as RFC 8032 and OpenSSL's raw private key use the seed.
	crypto_ed25519_key_pair(secretKey, publicKey, seed);
	crypto_wipe(seed, sizeof(seed));
	return B_OK;
}


extern "C" status_t
r5_security_ed25519_sign(const uint8* secretKey, const void* data,
	size_t size, uint8* signature)
{
	if (secretKey == NULL || signature == NULL || (data == NULL && size != 0))
		return B_BAD_VALUE;

	static const uint8 kEmpty = 0;
	crypto_ed25519_sign(signature, secretKey,
		data != NULL ? (const uint8*)data : &kEmpty, size);
	return B_OK;
}
