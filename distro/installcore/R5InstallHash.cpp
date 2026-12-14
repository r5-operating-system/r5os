/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "R5InstallHash.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../security/monocypher/monocypher.h"


static const char kBase64Alphabet[]
	= "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";


static void
base64_encode_nopad(const uint8_t* input, size_t length, std::string& out)
{
	out.clear();
	size_t i = 0;
	while (i + 3 <= length) {
		uint32_t v = ((uint32_t)input[i] << 16) | ((uint32_t)input[i + 1] << 8)
			| input[i + 2];
		out += kBase64Alphabet[(v >> 18) & 0x3f];
		out += kBase64Alphabet[(v >> 12) & 0x3f];
		out += kBase64Alphabet[(v >> 6) & 0x3f];
		out += kBase64Alphabet[v & 0x3f];
		i += 3;
	}
	size_t rest = length - i;
	if (rest == 1) {
		uint32_t v = (uint32_t)input[i] << 16;
		out += kBase64Alphabet[(v >> 18) & 0x3f];
		out += kBase64Alphabet[(v >> 12) & 0x3f];
	} else if (rest == 2) {
		uint32_t v = ((uint32_t)input[i] << 16) | ((uint32_t)input[i + 1] << 8);
		out += kBase64Alphabet[(v >> 18) & 0x3f];
		out += kBase64Alphabet[(v >> 12) & 0x3f];
		out += kBase64Alphabet[(v >> 6) & 0x3f];
	}
}


static int
base64_value(char c)
{
	const char* at = strchr(kBase64Alphabet, c);
	return c != '\0' && at != NULL ? (int)(at - kBase64Alphabet) : -1;
}


static bool
base64_decode_nopad(const std::string& text, uint8_t* out, size_t size)
{
	size_t bits = 0;
	uint32_t buffer = 0;
	size_t written = 0;
	for (size_t i = 0; i < text.size(); i++) {
		int value = base64_value(text[i]);
		if (value < 0)
			return false;
		buffer = (buffer << 6) | (uint32_t)value;
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			if (written == size)
				return false;
			out[written++] = (uint8_t)(buffer >> bits);
		}
	}
	return written == size;
}


static int
derive(const char* password, size_t length, const uint8_t* salt,
	uint8_t hash[R5_HASH_SIZE])
{
	size_t workBytes = (size_t)R5_HASH_MEMORY_KIB * 1024;
	void* workArea = malloc(workBytes);
	if (workArea == NULL)
		return -1;

	crypto_argon2_config config;
	config.algorithm = CRYPTO_ARGON2_ID;
	config.nb_blocks = R5_HASH_MEMORY_KIB;
	config.nb_passes = R5_HASH_PASSES;
	config.nb_lanes = R5_HASH_LANES;

	crypto_argon2_inputs inputs;
	inputs.pass = (const uint8_t*)password;
	inputs.salt = salt;
	inputs.pass_size = (uint32_t)length;
	inputs.salt_size = R5_HASH_SALT_SIZE;

	crypto_argon2(hash, R5_HASH_SIZE, workArea, config, inputs,
		crypto_argon2_no_extras);

	crypto_wipe(workArea, workBytes);
	free(workArea);
	return 0;
}


int
r5_install_hash_password(const char* password, size_t length,
	const uint8_t salt[R5_HASH_SALT_SIZE], std::string& encoded)
{
	uint8_t hash[R5_HASH_SIZE];
	if (derive(password, length, salt, hash) != 0)
		return -1;

	std::string saltText;
	std::string hashText;
	base64_encode_nopad(salt, R5_HASH_SALT_SIZE, saltText);
	base64_encode_nopad(hash, R5_HASH_SIZE, hashText);
	crypto_wipe(hash, sizeof(hash));

	char header[96];
	snprintf(header, sizeof(header), "$argon2id$v=19$m=%d,t=%d,p=%d$",
		R5_HASH_MEMORY_KIB, R5_HASH_PASSES, R5_HASH_LANES);
	encoded = std::string(header) + saltText + "$" + hashText;
	return 0;
}


bool
r5_install_check_password(const char* password, size_t length,
	const std::string& encoded)
{
	char header[96];
	snprintf(header, sizeof(header), "$argon2id$v=19$m=%d,t=%d,p=%d$",
		R5_HASH_MEMORY_KIB, R5_HASH_PASSES, R5_HASH_LANES);
	size_t headerLength = strlen(header);
	if (encoded.compare(0, headerLength, header) != 0)
		return false;
	std::string::size_type separator = encoded.find('$', headerLength);
	if (separator == std::string::npos)
		return false;

	uint8_t salt[R5_HASH_SALT_SIZE];
	uint8_t expected[R5_HASH_SIZE];
	uint8_t hash[R5_HASH_SIZE];
	if (!base64_decode_nopad(encoded.substr(headerLength,
			separator - headerLength), salt, sizeof(salt))
		|| !base64_decode_nopad(encoded.substr(separator + 1), expected,
			sizeof(expected))
		|| derive(password, length, salt, hash) != 0) {
		return false;
	}
	bool same = crypto_verify32(hash, expected) == 0;
	crypto_wipe(hash, sizeof(hash));
	return same;
}
