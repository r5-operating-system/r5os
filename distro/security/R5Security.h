/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * R5 Security Kit (libr5security.so).
 * Contract: docs/LIBR5.md ("Security Kit"); R5Book: security-kit.html.
 *
 * Cryptographic engine: Monocypher 4 (Argon2id, XChaCha20-Poly1305,
 * constant-time wipe). All calls are additive; shipped signatures do not
 * change.
 */
#ifndef _R5_SECURITY_H
#define _R5_SECURITY_H


#include <String.h>
#include <SupportDefs.h>

#include <stddef.h>


class BMessage;


namespace BSecurityKit {


class BSecureBuffer {
public:
								BSecureBuffer();
	explicit					BSecureBuffer(size_t size);
								~BSecureBuffer();

			status_t			InitCheck() const;

			status_t			Allocate(size_t size);
			status_t			SetTo(const void* data, size_t size);

			void				Wipe();
			void				Clear();

			uint8*				Data();
			const uint8*		Data() const;
			size_t				Size() const;
			bool				IsEmpty() const;

			bool				Equals(const BSecureBuffer& other) const;

	static	void				WipeMemory(void* data, size_t size);
	// Added 7 Dec 2026: wipes every value of the field "name" where the
	// message keeps it, then removes the field.
	static	void				WipeMessageField(BMessage& message,
									const char* name);

private:
								BSecureBuffer(const BSecureBuffer& other);
			BSecureBuffer&		operator=(const BSecureBuffer& other);

			uint8*				fData;
			size_t				fSize;
			status_t			fInitStatus;
			uint32				_reserved[4];
};


class BRandom {
public:
	static	status_t			Fill(void* buffer, size_t size);
	static	status_t			Fill(BSecureBuffer& buffer);
	static	status_t			Fill(BSecureBuffer& buffer, size_t size);
};


class BPasswordHash {
public:
	struct Parameters {
		uint32					memoryKiB;
		uint32					passes;
		uint32					lanes;
	};

	static	const uint32		kDefaultMemoryKiB = 65536;
	static	const uint32		kDefaultPasses = 3;
	static	const uint32		kDefaultLanes = 1;
	static	const uint32		kMinMemoryKiB = 8;
	static	const uint32		kMaxMemoryKiB = 1024 * 1024;
	static	const uint32		kMaxPasses = 64;
	static	const uint32		kMaxLanes = 16;
	static	const size_t		kDefaultSaltSize = 16;
	static	const size_t		kDefaultHashSize = 32;

	static	Parameters			DefaultParameters();

	static	status_t			DeriveKey(const void* password,
									size_t passwordLength,
									const void* salt, size_t saltLength,
									const Parameters& params,
									BSecureBuffer& outKey,
									size_t outLength = kDefaultHashSize);

	static	status_t			DeriveKey(const void* password,
									size_t passwordLength,
									const void* salt, size_t saltLength,
									const void* secretKey,
									size_t secretKeyLength,
									const void* associatedData,
									size_t associatedDataLength,
									const Parameters& params,
									BSecureBuffer& outKey,
									size_t outLength = kDefaultHashSize);

	static	status_t			Hash(const char* password, BString& outEncoded,
									const Parameters& params
										= DefaultParameters());

	static	status_t			Verify(const char* password,
									const char* encoded, bool* _matches);

	static	bool				NeedsRehash(const char* encoded,
									const Parameters& params
										= DefaultParameters());
};


class BSealedData {
public:
	static	const size_t		kKeySize = 32;
	static	const size_t		kNonceSize = 24;
	static	const size_t		kMacSize = 16;
	static	const size_t		kHeaderSize = 8;
	static	const size_t		kOverhead = kHeaderSize + kNonceSize + kMacSize;
	static	const uint8			kFormatVersion = 1;
	static	const uint8			kCipherXChaCha20Poly1305 = 1;

	static	status_t			Seal(const BSecureBuffer& key,
									const void* plaintext,
									size_t plaintextSize,
									const void* aad, size_t aadSize,
									void* outSealed, size_t outCapacity,
									size_t* _outSize);

	static	status_t			Open(const BSecureBuffer& key,
									const void* sealed, size_t sealedSize,
									const void* aad, size_t aadSize,
									BSecureBuffer& outPlaintext);

	static	status_t			SealToFile(const BSecureBuffer& key,
									const void* plaintext,
									size_t plaintextSize,
									const void* aad, size_t aadSize,
									const char* path);

	static	status_t			OpenFromFile(const BSecureBuffer& key,
									const char* path,
									const void* aad, size_t aadSize,
									BSecureBuffer& outPlaintext);
};


}	// namespace BSecurityKit


#ifdef __cplusplus
extern "C" {
#endif

/* Accounts step 5: the crypt() back end for an Argon2id PHC setting.
 * libroot's crypt() calls it through dlopen() for a setting that starts with
 * "$argon2id$". Returns buffer holding setting when key matches it, "*" when
 * it does not, or NULL with errno set when setting cannot be read or does
 * not fit. */
char*	r5_security_crypt(const char* key, const char* setting,
			char* buffer, size_t bufferSize);

/* Added 8 Dec 2026 (the R5 update service): Ed25519 signatures (RFC 8032).
 * A public key is 32 bytes, a signature 64 bytes. A secret key is 64 bytes:
 * the 32-byte seed followed by the public key. */
#define R5_ED25519_PUBLIC_KEY_SIZE	32
#define R5_ED25519_SECRET_KEY_SIZE	64
#define R5_ED25519_SIGNATURE_SIZE	64

/* B_OK when signature is a valid signature of the size bytes at data by
 * publicKey; B_NOT_ALLOWED when it is not; B_BAD_VALUE for NULL arguments. */
status_t	r5_security_ed25519_verify(const uint8* publicKey,
				const void* data, size_t size, const uint8* signature);

/* A new key pair from BRandom. The caller wipes secretKey when done
 * (BSecureBuffer::WipeMemory()). */
status_t	r5_security_ed25519_key_pair(uint8* secretKey, uint8* publicKey);

/* Signs the size bytes at data with secretKey. */
status_t	r5_security_ed25519_sign(const uint8* secretKey,
				const void* data, size_t size, uint8* signature);

#ifdef __cplusplus
}
#endif


#endif	// _R5_SECURITY_H
